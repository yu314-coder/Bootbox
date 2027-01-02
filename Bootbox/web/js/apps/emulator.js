/* ============================================================================
 * x86 Emulator — REAL software x86 CPU via v86 (WebAssembly interpreter, no JIT,
 * App-Store legal). Boots a guest OS image and actually executes real 16/32-bit
 * x86 code. This is the genuine way to run real .exe / .apk-class systems on iPad.
 *
 * Engine + BIOS are bundled locally (web/vendor/v86) so the emulator runs OFFLINE.
 * Default guests are the project's own built ISOs, streamed from the app via the
 * native `vmres://` scheme (range requests — the 400MB+ ISO is NOT loaded whole
 * into RAM):
 *   • MiniLinux i386  (vmres://iso/minilinux-i386.iso) — Linux + Wine, runs .exe
 *   • Android-x86 32  (vmres://iso/android-i386.iso)   — runs .apk
 *
 * Limits (honest): 32-bit only (no x86-64); v86 is an interpreter, so a full
 * distro boots slowly and is memory-hungry. With JIT (sideloaded build) it is
 * far faster. Modern 64-bit Windows cannot run here.
 * ============================================================================ */
(function () {
  // Local (offline) engine; CDN is only a fallback if a file is missing.
  const LIB = "vendor/v86/libv86.js";
  const WASM = "vendor/v86/v86.wasm";
  const BIOS = "vendor/v86/bios/seabios.bin";
  const VGABIOS = "vendor/v86/bios/vgabios.bin";

  // Guest profiles. No OS image is bundled in the app — every system is an ISO
  // the user downloads (Bootbox BIOS) or imports themselves, booted via "custom".
  //  • boot:"cdrom" → boot an ISO/disk image.   • boot:"q64" → 64-bit via QEMU-Wasm.
  //  • state        → optional gzipped v86 snapshot for instant restore: a hosted URL,
  //                   or an imported NAME.img auto-pairs with a NAME.img.state.gz beside it.
  const GUESTS = [
    { id: "custom",    name: "Windows / ISO / disk image…",                          boot: "cdrom",
      url: "", kind: "cdrom", ram: 512, vga: 32 },
    // tune max: Linux + X + Wine compile ~34K distinct blocks across 2 vCPUs; with the default 15000
    // the engine evicted and recompiled them nonstop, and under JavaScriptCore every recompiled block
    // leaves memory behind (a CPU-Z run grew the page by ~15 MB/s until WebKit killed it). 40000 holds
    // the working set (Mac-measured: no recompiles, growth ~5 MB/s); the engine still evicts the
    // least-recently-run blocks past it, and lowers the cap itself if the host refuses a compile.
    { id: "x64pw",     name: "Linux (Terminal)",  boot: "q64",
      // share + gcmem (build 35): WebKit's pool of executable memory filled up after a few minutes of
      // heavy use and everything new then ran in WebKit's own wasm interpreter - CPU-Z in the desktop,
      // run six times in one boot (Mac WebKit, 4 vCPUs): 11.4/30 then 1.1/2.8 five times before,
      // 10.7/24, 11.5/33, 12.3/36, 13.6/36, 13.9/37, 13.7/37 with these. Build 35 paid with the regions
      // (CoreMark 3000 -> 2080, sysbench 311 -> 200). regtier (build 36): regions are shared too and only
      // built around blocks that stay very hot after compiling alone - CoreMark 2735, sysbench 277 / 644,
      // CPU-Z six times 10.7-12.6 / 28-32 (regions for every hot block: 2 passes; regtier 20000: 5).
      base: "vendor/qemu-aload/", url: "", ram: 1536, tune: { max: 40000, tsc: 1, lazywasm: 1, share: 1, gcmem: 300, regtier: 200000 }, fastTci: true,
      pack: { key: "linux-terminal", v: 6, api: [1, 1] },   // guest updates: see PACK_INDEX_URL below
      cpuModelId: "Bootbox x86-64 (emulated in WebAssembly)" },   // CPU-Z "Specification" (run.js)
    // Lightweight graphical desktop: its OWN image. openbox/tint2 + a bash terminal, PCManFM, the bbweb
    // browser (WebKitGTK, v10) + Dillo, Python, mc, CPU-Z/glmark2 (v9). Reuses the x86_64 engine (wasm shared from
    // qemu-aload — no duplication). The image auto-starts the desktop, so boot64 sends no start-desktop.
    { id: "x64pwd",    name: "Linux (Desktop)",  boot: "q64",
      // The engine (out.js + wasm + terminal files) is the Terminal guest's, loaded from ITS folder: this guest
      // used to keep its own copy of out.js beside a wasm path into qemu-aload, and that copy went stale when the
      // engine was rebuilt (builds 22-27: "import function a:tc must be callable" - the desktop never started).
      base: "vendor/qemu-desktop/", engineBase: "vendor/qemu-aload/", url: "", ram: 1536, gui: true,
      tune: { max: 40000, tsc: 1, lazywasm: 1, share: 1, gcmem: 300, regtier: 200000 }, fastTci: true, cpuModelId: "Bootbox x86-64 (emulated in WebAssembly)",
      gpu: true, directDisplay: true,   // same reason as x64pw
      pack: { key: "linux-desktop", v: 30, api: [1, 2], resume: { ram: 1536, cpus: 8 } } },
    // directDisplay (desktop v21 + build 24 engine): the guest's Xorg draws on a virtio GPU and the viewer reads
    // that screen straight from the engine's memory; pointer and keys go to a virtio tablet + keyboard through the
    // engine's input mailbox (bbdirect.js). No VNC server, no encoding, no network hop. Needs the GPU bridge (its
    // worker hands the page the shared memory); with GPU Acceleration off the desktop keeps Xvnc.
    // gpu (desktop v19 + build 15 engine): the Bootbox GPU bridge device (engine/bbgpu). Guest OpenGL draws on
    // the iPad's GPU through WebGL2 in the device's own worker; when WebGL2 is not available there the device
    // reports it and Mesa in the guest stays on llvmpipe, so it is safe to leave on.
    // tsc=1 (build 100 engine): every guest RDTSC used to take one global lock around a JavaScript
    // clock call - 4 threads reading the clock ran 22x slower per call than 1. Lock-free now (Linux
    // guests; Android keeps the old path until verified there). CPU-Z itself isn't clock-bound: its
    // scores didn't change (WebKit, 4 vCPUs, ~11 / ~21 either way). hotshare=1 exists in the engine but
    // measured no gain, so it stays off.
    { id: "android64", name: "Android", boot: "q64",
      // v10 (Nov 2026): ARM64 Android (arm64-v8a, so ARM-only apps run) on the aarch64 build of the same engine.
      base: "vendor/qemu-android/", engineBase: "vendor/qemu-aarch64/", wasm: "qemu-system-aarch64.wasm",
      url: "", ram: 1024, minRam: 1024, maxRam: 1024, cores: 4, minCores: 4, maxCores: 4, gui: true, android: true,   // RAM + cores fixed by the warm snapshot
      // Android's code footprint overflows the engine's default 15000 live compiled blocks (shared by
      // all 4 vCPUs) → constant evict/recompile churn. Mac-measured cold Settings launch: v3 1-core 605s,
      // v4 4-core 314s, v4 + max=45000 53-109s. A host that can't hold that many just interprets past it.
      // lazywasm (build 107): Mac harness cold launch Settings 38.6 -> 34.0 s, Contacts 30.8 -> 21.4 s.
      // 1.1: the Fast hot-loop interpreter and the lock-free guest TSC, like the Linux guests (Android was left
      // on the Classic interpreter, which WebKit runs bimodally). macOS WebKit, same engine, Settings / Contacts /
      // Settings again: 8.1 / 6.2 / 5.0 s -> 6.0 / 3.6 / 1.4 s (and 5.3 / 3.0 / 2.0 s in a repeat).
      // Build 37: the Linux guests' protections for WebKit's pool of executable memory (one module for all
      // vCPUs, forced full collections, regions as a second tier). Five CoreMark runs with a Settings launch
      // between each: pool 174 MB -> 112-125 MB, CoreMark 2530-2640 -> 3090-3310.
      tune: { max: 45000, lazywasm: 1, tsc: 1, share: 1, gcmem: 300, regtier: 20000, regionhot: 0 }, fastTci: true,
      pack: { key: "android", v: 16, api: [2, 2] } },
    // (The ARM64 guest — vendor/qemu-aarch64/, its own engine — is no longer offered: the systems are
    // Linux Desktop, Linux Terminal, Android, and the Windows images through the ISO/disk path.)
  ];

  // The 64-bit Linux rootfs (~213 MB compressed) is NOT bundled in the app — it's hosted on a GitHub
  // release and downloaded ONCE on first boot, then cached in the imports store (LocalServer.swift
  // serves it from there for subsequent boots). Keeps the app download small. Keyed by guest base.
  // Each base lists the file(s) to fetch on first boot. Cache filenames are TAGGED with the inflated
  // byte size so a rebuilt image (different size → different name → fresh download) can never stale-
  // cache against the bundled load.js. The amd64 engine wasm is bundled (only the rootfs downloads);
  // the aarch64 guest downloads BOTH its engine wasm AND rootfs (neither is bundled — keeps the app
  // small). LocalServer.swift resolves these same names. BUMP the size tag when re-uploading an image.
  const ROOTFS_REMOTE = {
    // `size` = the exact release-asset byte count: the native side re-downloads on any
    // mismatch (build 64 — heals caches poisoned by a saved GitHub error body, the
    // on-device "TypeError: Load failed" bug) and rejects truncated transfers.
    "vendor/qemu-aload/": { files: [
      // v5 (build 71): WINE-OPTIMIZED (manim unbundled — download back to
      // ~310MB). WINEESYNC=1 + WINEDEBUG=-all defaults (PATH wrapper + profile), deeper warm-up
      // (cmd/notepad/winecfg/regedit/winemine first-runs paid at build time), FontSmoothing off,
      // Xvnc early-start kept. Pairs with the 3392MB-heap cx16 engine + tb-size 256 (wine's PE
      // working set). Mac-verified: boot t+25s, wrapper+esync live, X-IS-UP.
      // v6 (Dec 2026): the desktop image's faster kernel (see linux-desktop v29), and no saved machine state any more (45 MB, unused).
      { url: "https://github.com/yu314-coder/Bootbox/releases/download/linux64-v6/qemu64-v6-rootfs.data.gz",
        name: "qemu64-v6-rootfs-901314560.data.gz", mb: 294, size: 293795759 },
    ] },
    "vendor/qemu-aarch64/": { files: [
      { url: "https://github.com/yu314-coder/Bootbox/releases/download/linux-arm64-v1/qemu-aarch64-engine.wasm.gz",
        name: "qemu-aarch64-engine-16240484.wasm.gz", mb: 4, size: 4142861 },
      { url: "https://github.com/yu314-coder/Bootbox/releases/download/linux-arm64-v1/qemu-aarch64-rootfs.data.gz",
        name: "qemu-aarch64-rootfs-265519785.data.gz", mb: 57, size: 60000998 },
    ] },
    "vendor/qemu-desktop/": { files: [   // x86_64 engine shared from qemu-aload; only the rootfs downloads
      // desktop v9 (build 95): v8's openbox desktop + a Benchmarks section in the Apps menu - CPU-Z
      // (64-bit Wine, warmed prefix) and glmark2 on Mesa llvmpipe, preinstalled; Xvnc -DeferUpdate 10.
      // 9b (build 96): v9 passed Xvnc an option it doesn't know (-DeferUpdate) - the display server
      // exited at once and the desktop never came up. New file name so cached broken copies are replaced.
      // v10 (build 98): bash terminal (completion, history search, htop/ncdu/nano/vim/tmux/jq/fastfetch...),
      // bbweb = a WebKitGTK browser with full JavaScript (Dillo stays as the lite one),
      // Node.js removed, Apps-menu helper without xdotool, lazy bash completion (new terminal 1.4 -> 0.15 s).
      // v11 (build 100): CPU-Z (window) answers CPU-Z's "error code 0x45A (1114) during initialization"
      // dialog itself - its kernel driver can't load under Wine; CPU-Z runs fine without it.
      // v12 (build 101): Benchmarks hub (CPU-Z, 7-Zip, sysbench, GPU, web benchmark, saved results),
      // categorized menu + text editor / calculator / image viewer / archiver, per-core CPU widget,
      // browser pre-started after boot and kept running when closed, Lite mode, clearer CPU name.
      // v13-v14 (builds 102-103): faster Linux browser (one web process, mimalloc, ad blocker); Web opens
      // in the app's native browser. v15 (build 106): hub "Run all", glmark2 from the hub, the boot
      // terminal waits for its real width before the first prompt.
      // v21 (build 24): direct display - Xorg on a virtio GPU, the screen read straight from the engine's
      // memory and the pointer/keys on a virtio tablet + keyboard (no VNC server in the guest); 24-bit colour.
      // v23 (Dec 2026): GPU bridge driver without per-frame waits - the window position is asked from the X
      // server every 100 ms (was two round trips per frame) and a swap no longer waits for the GPU to finish
      // (one frame in flight): glmark2 on the same Mac, same boot, about 100 -> 500-2300 frames per second.
      // v24 (Dec 2026): the driver reuses the memory of freed buffers - drawing from client vertex arrays
      // no longer takes a page fault per 4 KB every frame (glmark2 build:use-vbo=false 139 -> about 1800).
      // v28 (Dec 2026): the driver lets several small frames be ahead of the host (it stopped the guest each
      // time a frame went to the page) and makes 2 device accesses per frame instead of 4: glmark2 scenes +7..81%.
      // v29 (Dec 2026): guest kernel built for speed, without the debug checks and the workarounds for real-CPU
      // side channels (no effect on an emulated CPU): 42% fewer instructions to start a program.
      // v30 (Jan 2027): the same system with a started desktop in it (/pack/vm.state, engine/desktop-state): a start
      // continues from there and shows the desktop in seconds instead of booting for half a minute.
      { url: "https://github.com/yu314-coder/Bootbox/releases/download/linux-desktop-v30/qemu-desktop30-rootfs.data.gz",
        name: "qemu-desktop30-rootfs-1474205367.data.gz", mb: 492, size: 491788993 },
    ] },
    // Android is a full AOSP x86_64 userspace on Bootbox's QEMU guest kernel.
    // The rootfs is download-on-demand; the x86_64 engine is shared with Linux.
    "vendor/qemu-android/": { files: [
      // v6 (build 95): 800x600 @125 dpi (same layout, ~40% fewer pixels to render and compose) with HWUI
      // on Skia/Vulkan instead of ANGLE GL (cold app launches ~2x faster); Settings, Files, the WebView
      // browser, Gallery, Contacts, Clock and Calendar were launched before the snapshot so the ones
      // still in memory resume instead of cold-starting; plain touchscreen + keyboard (v5), no bg dexopt.
      // v7 (Nov 2026): Android renders on the iPad's GPU (Bootbox GPU bridge: Mesa on WebGL2 instead of
      // SwiftShader on the emulated CPU), the snapshot carries the GPU state; Lawnchair (Pixel-style home),
      // gesture navigation, Material You colours from an original wallpaper; apps AOT-compiled and warmed.
      // v8 (build 18): SurfaceFlinger's screen is presented straight on the GPU (no per-frame readback + VNC
      // copy): drawer open/close median frame 300 -> 200 ms, guest CPU -52%; working quick-settings tiles.
      // v9 (build 19): GPU driver thread-safety - a window-buffer import on a helper thread no longer races
      // the RenderThread on the bridge's ring/heap (it could spin forever: ~half a CPU lost at idle).
      // v10 (Nov 2026): ARM64 Android (arm64-v8a) on the aarch64 engine, so apps with ARM-only native code run.
      // No container runtime (an initramfs prepares the devices and starts Android's init); every UI process on
      // the GPU bridge (Mesa bbgpu for arm64; the bridge's PCI decoding is enabled at boot - without it every
      // process silently fell back to CPU rendering). Mac harness: app-drawer frames 53 ms median / 97 ms p90.
      // v11 (Nov 2026): the display runs at 60 Hz (was 15: touch input was handled and frames shown only every
      // 66 ms); background compilation done before the snapshot. (The zygote-restart ICU abort was an engine
      // miscompile - 32-bit add-with-carry - fixed in the build-22 engine: Android now recovers by itself.)
      // v12 (Nov 2026): direct touch - finger events reach Android's touchscreen (virtio-multitouch) straight from
      // the viewer through the engine's shared mailbox, no VNC/network hop; Back/Home/Recents buttons instead of
      // gestures (the gesture monitors woke SystemUI + the launcher on every finger move); the jank monitor no
      // longer forks a tracer per dropped frame. Mac harness Settings drags: frames during a drag 2.5 -> 5,
      // frame gap p90 200 -> 124 ms, first frame after touch 334 -> 272 ms median.
      // v13 (Nov 2026): zram in the kernel - idle app memory is compressed in RAM (~4x) instead of squeezing the
      // page cache, so apps stay alive and launches stop re-reading ~230 MB of system files (switching back to
      // Settings after other apps 15 -> 2.8 s, cold launches ~2x faster); nokaslr/kpti=0 (the kernel forced
      // page-table isolation on and the emulator flushed its TLB on every syscall: 21 -> 4.5 us).
      // v14 (Nov 16): v13 resumed with an EMPTY BLACK HOME SCREEN - the launcher's window was hidden when the snapshot
      // was taken (a race at the end of the preparation; nobody looked at the capture's screenshot). Same system,
      // captured with the home screen checked.
      // v15 (Dec 2026): typing works - the guest's display / input bridge mapped letters onto key codes as if the
      // codes were alphabetical (e typed g, x typed /, m pressed Shift); a real web browser on the home screen
      // (Web: Android's WebView behind a toolbar, address / search bar and tabs, ubuntu-build/android-arm/web)
      // instead of the WebView test shell; the clock and the default route are set by a service in the guest
      // from the time the app writes into the pack share, so HTTPS works right after a resume.
      // v16 (Dec 2026): less memory, for iPhones - the guest has 1024 MB instead of 1280, system apps without a
      // use here are gone (camera, contacts, calendar, Bluetooth, NFC, printing, ...), and unused guest memory is
      // zeroed before the state is saved (the engine skips empty pages). Needs "-m 1024" on the QEMU command
      // line: pack api 2.
      { url: "https://github.com/yu314-coder/Bootbox/releases/download/android64-v16/qemu-android64-v16.data.gz",
        name: "qemu-android64-arm16-1957645161.data.gz", mb: 903, size: 947165764 },
    ] },
  };
  // iPhone: iOS ends a web page at 2048 MB on every iPhone, whatever its memory (iPads allow far more), so Android
  // has its own image there - the same system saved with 768 MB of guest memory - and smaller buffers for
  // translated code and the disks. The browser's memory for compiled blocks grew with every app opened (past
  // 2 GB after five of them), so fewer blocks stay compiled: 1.75 GB at most in ten minutes of steady use.
  const IS_PHONE = /iPhone|iPod/.test(navigator.userAgent);
  const PHONE_ANDROID = {
    url: "https://github.com/yu314-coder/Bootbox/releases/download/android64-phone1/qemu-android64-phone1.data.gz",
    name: "qemu-android64-phone1-1833623170.data.gz", mb: 887, size: 930086464, rawSize: 1833623170, files: [
      { filename: "/pack/Image", start: 0, end: 38728192 },
      { filename: "/pack/efi-virtio.rom", start: 38728192, end: 38888960 },
      { filename: "/pack/initrd.gz", start: 38888960, end: 39547853 },
      { filename: "/pack/rootfs.bin", start: 39547853, end: 652526541 },
      { filename: "/pack/userdata.qcow2", start: 652526541, end: 1043317709 },
      { filename: "/pack/vm.state", start: 1043317709, end: 1833623170 } ] };
  // The Linux desktop gets 896 MB of memory on an iPhone, and a saved machine continues only with the memory it was
  // saved with: the same system as the iPad's v30, its started desktop saved with 896 MB.
  const PHONE_DESKTOP = {
    url: "https://github.com/yu314-coder/Bootbox/releases/download/linux-desktop-phone1/qemu-desktop30p-rootfs.data.gz",
    name: "qemu-desktop30p-rootfs-1416179358.data.gz", mb: 474, size: 473933781, rawSize: 1416179358, resume: { ram: 896, cpus: 4 }, files: [
      { filename: "/pack/bios-256k.bin", start: 0, end: 262144 },
      { filename: "/pack/bzImage", start: 262144, end: 4612096 },
      { filename: "/pack/efi-virtio.rom", start: 4612096, end: 4772864 },
      { filename: "/pack/kvmvapic.bin", start: 4772864, end: 4782080 },
      { filename: "/pack/linuxboot_dma.bin", start: 4782080, end: 4783616 },
      { filename: "/pack/rootfs.bin", start: 4783616, end: 1249560064 },
      { filename: "/pack/vgabios-stdvga.bin", start: 1249560064, end: 1249599488 },
      { filename: "/pack/vm.state", start: 1249599488, end: 1416179358 } ] };
  if (IS_PHONE) {
    const a = GUESTS.find((g) => g.id === "android64"), cfg = ROOTFS_REMOTE[a.base];
    Object.assign(a, { ram: 768, minRam: 768, maxRam: 768, tbSizeMB: 96, diskCacheMB: 12, pack: { key: "android-phone", v: 1, api: [1, 1] } });
    Object.assign(a.tune, { max: 12000, sharemax: 1000, sharettl: 60 });
    cfg.replaces = [cfg.files[0].name, "qemu-android64-arm15-2441148485.data.gz"];   // the iPad images: ~2 GB each, not used here
    cfg.files = [PHONE_ANDROID];
    const d = GUESTS.find((g) => g.id === "x64pwd"), dcfg = ROOTFS_REMOTE[d.base];
    Object.assign(d, { ram: 896, minRam: 896, maxRam: 896, pack: { key: "linux-desktop-phone", v: 1, api: [2, 2], resume: PHONE_DESKTOP.resume } });
    dcfg.replaces = [dcfg.files[0].name];   // the iPad image, downloaded by build 33 or 34
    dcfg.files = [PHONE_DESKTOP];
  }
  // The boot menu (biosmenu.js) shows whether each system is downloaded and how big it is.
  window.BootboxPacks = Object.fromEntries(GUESTS.filter(g => ROOTFS_REMOTE[g.base]).map(g => [g.id, ROOTFS_REMOTE[g.base].files]));
  // Ensure the guest's rootfs is present before booting: trigger the native download (BinaryBridge
  // "download" → Downloader, progress via "downloadProgress" events) and wait for it. No-op for
  // bundled guests or when the native bridge isn't present (e.g. the Mac test harness).
  // Expand a downloaded guest pack (NAME.data.gz → NAME.data) once, on disk (BinaryBridge "gunzip":
  // atomic .part → rename, deletes the .gz on success). LocalServer then serves the raw pack with Range
  // and load.js reads the guest disk on demand (vendor/qemu/lazypack.js) instead of loading the whole
  // pack — up to 1.9 GB — into page memory, which failed on the iPad ("TypeError: Load failed").
  // Resolves true when NAME.data exists (already or now); false when the .gz isn't downloaded yet.
  async function expandPack(gzName, rawName, g, status, ui) {
    let r;
    try { r = await Bridge.call("binary", "gunzip", { src: gzName, dst: rawName }); }
    catch (e) { return false; }                      // "source not found": download it first
    if (r && r.cached) return true;
    const label = g.android ? "Android image" : "Linux image";
    const rawSize = +((/-(\d{6,})\.data$/.exec(rawName) || [])[1] || 0);   // the size tag in the name
    try { if (ui) ui.prepare({ name: rawName, rawSize }); } catch (e) {}
    await new Promise((resolve, reject) => {
      const handler = (p) => {
        if (!p || p.name !== rawName) return;
        if (p.done) { if (Bridge.offEvent) Bridge.offEvent("gunzipProgress", handler); p.ok ? resolve() : reject(new Error(p.error || "expand failed")); return; }
        const pct = p.total > 0 ? Math.round(p.received / p.total * 100) + "%" : ((p.received / 1048576) | 0) + " MB";
        try { status.textContent = "Preparing the " + label + " (one-time, stays on this device)… " + pct; } catch (e) {}
        try { if (ui) ui.prepareProgress(p.received, p.total || 0); } catch (e) {}
      };
      Bridge.onEvent("gunzipProgress", handler);
    });
    return true;
  }

  /* ---------------------------------------------------------------------------------------- *
   *  Guest updates: newer Linux / Android images without an app update                        *
   * ---------------------------------------------------------------------------------------- *
   * ROOTFS_REMOTE above is the image this build was made with. A small version list hosted on
   * GitHub (PACK_INDEX_URL - one release asset, replaced whenever an image is published) names
   * newer ones. Each entry is plain data: where the image is, its size, the table of files
   * inside it, optionally the QEMU arguments it needs, and `api` - the level of app/engine
   * support it relies on. A guest here says which levels it can run (pack.api = [min, max]) and
   * takes the newest entry inside that range, so every app version - this one or a later one -
   * gets the newest image it can actually boot, and never one it cannot. Nothing executable is
   * downloaded: the engine and the loader stay the ones in the app.
   *
   * Raise `api` in the list when an image needs something older apps lack (a new device, a new
   * display path); raise a guest's pack.api when the app gains or drops that support.
   * Testing: a file "bootbox-guests-test.json" in the imports folder replaces the hosted list.
   */
  const PACK_INDEX_URL = "https://github.com/yu314-coder/Bootbox/releases/download/guest-index/guests.json";
  const PACK_URL_PREFIX = "https://github.com/yu314-coder/Bootbox/releases/download/";
  const PACK_INDEX_FILE = ".bootbox-guests.json", PACK_TEST_FILE = "bootbox-guests-test.json";
  const LS_PACK_INDEX = "bb.packIndex", LS_PACK_GOOD = "bb.packGood.";
  let packIndex = null, packIndexTest = false, packIndexP = null;
  try { packIndex = JSON.parse(localStorage.getItem(LS_PACK_INDEX) || "null"); } catch (e) {}

  const onBridge = () => !!(window.Bridge && typeof Bridge.call === "function" && Bridge.onDevice !== false && location.protocol === "http:");
  const rawName = (n) => n.replace(/\.gz$/, "");
  function validPackEntry(e, anyUrl) {
    if (!e || typeof e !== "object") return false;
    if (!(Number.isFinite(e.v) && e.v > 0 && Number.isInteger(e.api) && e.api > 0)) return false;
    if (typeof e.name !== "string" || !/^[A-Za-z0-9][A-Za-z0-9._-]{3,120}\.data\.gz$/.test(e.name)) return false;
    if (typeof e.url !== "string" || !(anyUrl ? /^https?:\/\//.test(e.url) : e.url.indexOf(PACK_URL_PREFIX) === 0)) return false;
    if (!(Number.isInteger(e.size) && e.size > 0 && Number.isInteger(e.rawSize) && e.rawSize > 0)) return false;
    if (!Array.isArray(e.files) || !e.files.length || e.files.length > 64) return false;
    let end = 0;
    for (const f of e.files.slice().sort((a, b) => a.start - b.start)) {
      if (!f || typeof f.filename !== "string" || !/^\/pack\/[A-Za-z0-9._-]+$/.test(f.filename)) return false;
      if (!(Number.isInteger(f.start) && Number.isInteger(f.end) && f.start === end && f.end >= f.start)) return false;
      end = f.end;
    }
    if (end !== e.rawSize) return false;
    if (e.args != null && !(Array.isArray(e.args) && e.args.length < 200 && e.args.every((a) => typeof a === "string" && a.length < 4000))) return false;
    return true;
  }
  function importNames() { return Bridge.call("binary", "list", {}).then((r) => (Array.isArray(r) ? r : (r && r.result) || [])).catch(() => []); }
  // Download `url` into the imports store as `name` (BinaryBridge -> Downloader) and wait for it.
  function nativeDownload(url, name, size, onProgress) {
    return new Promise((resolve, reject) => {
      const handler = (p) => {
        if (!p || p.name !== name) return;
        if (p.done) { if (Bridge.offEvent) Bridge.offEvent("downloadProgress", handler); p.ok ? resolve(false) : reject(new Error(p.error || "download failed")); return; }
        if (onProgress) { try { onProgress(p); } catch (e) {} }
      };
      Bridge.onEvent("downloadProgress", handler);
      Bridge.call("binary", "download", { url, name, size: size || 0 }).then((r) => {
        if (r && r.cached) { if (Bridge.offEvent) Bridge.offEvent("downloadProgress", handler); resolve(true); }
      }).catch((e) => { if (Bridge.offEvent) Bridge.offEvent("downloadProgress", handler); reject(new Error("couldn't start the download — " + ((e && e.message) || e))); });
    });
  }
  async function readImportJson(name) {
    const r = await fetch(location.origin + "/vmres/" + name + "?t=" + Date.now(), { cache: "no-store" });
    if (!r.ok) throw new Error("HTTP " + r.status);
    return JSON.parse(await r.text());
  }
  // Fetch the version list (once per app start; quietly keeps the last good copy when offline).
  function refreshPackIndex() {
    if (packIndexP) return packIndexP;
    if (!onBridge()) return (packIndexP = Promise.resolve(packIndex));
    packIndexP = (async () => {
      try {
        if ((await importNames()).includes(PACK_TEST_FILE)) {
          const t = await readImportJson(PACK_TEST_FILE);
          if (t && t.guests) { packIndex = t; packIndexTest = true; return packIndex; }
        }
      } catch (e) { console.warn("guest updates: test list unreadable:", e); }
      try {
        await Bridge.call("binary", "delete", { name: PACK_INDEX_FILE });
        await nativeDownload(PACK_INDEX_URL, PACK_INDEX_FILE, 0);
        const j = await readImportJson(PACK_INDEX_FILE);
        if (j && j.format === 1 && j.guests && typeof j.guests === "object") {
          packIndex = j;
          try { localStorage.setItem(LS_PACK_INDEX, JSON.stringify(j)); } catch (e) {}
        }
      } catch (e) { console.warn("guest updates: version list not fetched (" + ((e && e.message) || e) + "); using the last known one"); }
      return packIndex;
    })();
    return packIndexP;
  }
  // The images guest `g` can boot, newest first; the last one is always the built-in image.
  function packChoices(g) {
    const cfg = ROOTFS_REMOTE[g && g.base];
    if (!cfg || !g.pack) return [];
    const f0 = cfg.files[0];
    const builtin = { v: g.pack.v, name: f0.name, url: f0.url, size: f0.size, mb: f0.mb, builtin: true };
    const fits = (e) => validPackEntry(e, packIndexTest) && e.api >= g.pack.api[0] && e.api <= g.pack.api[1] && e.v > g.pack.v && e.name !== f0.name;
    const out = [];
    const list = (packIndex && packIndex.guests && packIndex.guests[g.pack.key]) || [];
    const best = (Array.isArray(list) ? list : []).filter(fits).sort((a, b) => b.v - a.v)[0];
    if (best) out.push(best);
    let good = null;   // the updated image that last booted here: the fallback when the newest can't be fetched
    try { good = JSON.parse(localStorage.getItem(LS_PACK_GOOD + g.pack.key) || "null"); } catch (e) {}
    if (good && validPackEntry(good, true) && good.api >= g.pack.api[0] && good.api <= g.pack.api[1] && good.v > g.pack.v &&
        good.name !== f0.name && !out.some((e) => e.name === good.name)) out.push(good);
    out.sort((a, b) => b.v - a.v);
    out.push(builtin);
    return out;
  }
  // For the boot menu: which image files belong to guest `id`, and whether a newer one is waiting.
  window.BootboxUpdates = {
    refresh: refreshPackIndex,
    state(id) {
      const g = GUESTS.find((x) => x.id === id);
      const c = g ? packChoices(g) : [];
      return { choices: c.map((e) => ({ v: e.v, name: e.name, mb: e.mb || Math.round(e.size / 1e6), builtin: !!e.builtin })) };
    },
  };
  if (onBridge()) setTimeout(() => { refreshPackIndex(); }, 1500);   // early, so the boot menu can say "update"


  /* ---------------------------------------------------------------------------------------- *
   *  Download screen: the first start of a system fetches its image (0.3 - 1 GB)              *
   * ---------------------------------------------------------------------------------------- *
   * A card over the guest screen instead of one line of small print at the bottom: what is being
   * fetched, how far it is, how fast, how long is left, the three steps (download, unpack, start),
   * a Cancel button, and on failure the reason with Try again. Shown only once a transfer really
   * starts, so a system that is already on the device never flashes it.
   */
  function makeDownloadCard(host, g, hooks) {
    hooks = hooks || {};
    const escH = (t) => String(t == null ? "" : t).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));
    const sysName = g.android ? "Android" : (g.name || "Linux").replace(/\s*\(64-bit.*$/, "");
    // decimal units, like the boot menu's "294 MB" and the storage figures iOS shows
    const size = (b) => b >= 1e9 ? (b / 1e9).toFixed(b >= 1e10 ? 0 : 1) + " GB" : Math.max(0, Math.round(b / 1e6)) + " MB";
    const dur = (sec) => sec < 60 ? "under a minute" : sec < 5400 ? "about " + Math.round(sec / 60) + " min" : "about " + (sec / 3600).toFixed(1) + " h";
    let el = null, cur = null, samples = [], failResolve = null;
    function ensure() {
      if (el) return;
      if (!document.getElementById("bb-dl-style")) {
        const st = document.createElement("style"); st.id = "bb-dl-style";
        st.textContent =
          /* (#screen_container>div: the guest pane styles its direct children as a green monospace text screen) */
          "#screen_container>div.bb-dl{position:absolute;inset:0;z-index:70;display:flex;align-items:center;justify-content:center;padding:16px;overflow:auto;" +
            "background:radial-gradient(120% 90% at 50% 0,#0f1d34,#05080f);white-space:normal;cursor:default!important;transform:none;" +
            "font:500 14px/1.45 -apple-system,BlinkMacSystemFont,'SF Pro Text','Segoe UI',system-ui,sans-serif;color:#cfe3ff}" +
          ".bb-dl-card{width:min(520px,100%);margin:auto;padding:24px 26px 20px;border:1px solid #1d3a59;border-radius:16px;background:rgba(8,18,32,.9);box-shadow:0 14px 50px #000a}" +
          ".bb-dl-hd{display:flex;align-items:center;gap:14px;margin-bottom:18px}" +
          ".bb-dl-hd>div:last-child{min-width:0}.bb-dl-ic{width:52px;height:52px;flex:0 0 52px;border-radius:13px;display:grid;place-items:center;font-size:28px;background:linear-gradient(145deg,#16243c,#0e1829);border:1px solid #253858}" +
          ".bb-dl-t{font-size:19px;font-weight:700;color:#eaf4ff;line-height:1.25}" +
          ".bb-dl-st{color:#8b9cb9;font-size:13.5px;margin-top:2px}" +
          ".bb-dl-row{display:flex;align-items:baseline;gap:10px;margin-bottom:8px}" +
          ".bb-dl-pct{font-size:30px;font-weight:700;color:#eaf4ff;letter-spacing:-.5px;font-variant-numeric:tabular-nums;line-height:1}" +
          ".bb-dl-amt{margin-left:auto;color:#9fb3d1;font-size:13.5px;font-variant-numeric:tabular-nums;text-align:right}" +
          ".bb-dl-bar{height:10px;border-radius:99px;background:rgba(255,255,255,.08);overflow:hidden}" +
          ".bb-dl-bar i{display:block;height:100%;width:0;border-radius:99px;background:linear-gradient(90deg,#1d74e0,#5ab0ff);transition:width .3s}" +
          ".bb-dl-bar.wait i{width:35%!important;animation:bbdlslide 1.3s ease-in-out infinite}" +
          "@keyframes bbdlslide{0%{margin-left:-35%}100%{margin-left:100%}}" +
          ".bb-dl-eta{min-height:20px;margin:8px 0 14px;color:#8b9cb9;font-size:13px;font-variant-numeric:tabular-nums}" +
          ".bb-dl-steps{list-style:none;margin:0;padding:12px 0 2px;border-top:1px solid #16304d}" +
          ".bb-dl-steps li{display:flex;align-items:center;gap:10px;padding:4px 0;color:#5f7193}" +
          ".bb-dl-steps li.done{color:#8fb3d9}.bb-dl-steps li.on{color:#eaf4ff;font-weight:650}" +
          ".bb-dl-steps b{width:20px;height:20px;flex:0 0 20px;display:grid;place-items:center;border-radius:50%;font-size:12px;font-weight:600;border:1.5px solid #2a3d5c}" +
          ".bb-dl-steps li.done b{background:#1d74e0;border-color:#1d74e0;color:#fff}" +
          ".bb-dl-steps li.on b{border-color:#4aa3ff;border-top-color:transparent;animation:bbdlspin .9s linear infinite}" +
          "@keyframes bbdlspin{to{transform:rotate(360deg)}}" +
          ".bb-dl-hint{margin-top:12px;color:#6f84a6;font-size:12.5px}" +
          ".bb-dl-err{margin:2px 0 4px;padding:12px 14px;border-radius:11px;border:1px solid rgba(255,123,114,.4);background:rgba(255,123,114,.09);color:#ffc9c4;font-size:13.5px}" +
          ".bb-dl-err b{display:block;color:#ffe3e0;font-size:15px;margin-bottom:3px}" +
          ".bb-dl-err small{display:block;margin-top:6px;color:#c79d99;font:500 11.5px ui-monospace,Menlo,monospace;word-break:break-word}" +
          ".bb-dl-btns{display:flex;gap:10px;justify-content:flex-end;margin-top:16px;flex-wrap:wrap}" +
          ".bb-dl-btn{min-height:42px;padding:0 18px;border-radius:10px;border:1px solid #253858;background:#101a2c;color:#e8eefa;font-size:15px;font-weight:600;font-family:inherit;cursor:pointer}" +
          ".bb-dl-btn:active{transform:scale(.98)}" +
          ".bb-dl-btn.pri{background:linear-gradient(#2b86f0,#1b6fdb);border-color:#3d93f5;color:#fff}" +
          ".bb-dl-btn:disabled{opacity:.5}" +
          /* iPhone sideways: everything must fit ~250 px - no step list, smaller header */
          "@media (max-height:500px){.bb-dl{padding:8px}.bb-dl-card{padding:14px 18px 12px;width:min(560px,100%)}.bb-dl-hd{margin-bottom:10px;gap:10px}" +
            ".bb-dl-ic{width:36px;height:36px;flex-basis:36px;font-size:20px;border-radius:9px}.bb-dl-t{font-size:16px}.bb-dl-steps{display:none}" +
            ".bb-dl-pct{font-size:24px}.bb-dl-eta{margin:6px 0 4px}.bb-dl-hint{margin-top:4px}.bb-dl-btns{margin-top:8px}.bb-dl-btn{min-height:36px}}" +
          "@media (max-width:420px){.bb-dl-card{padding:18px 16px 14px}.bb-dl-pct{font-size:26px}.bb-dl-btn{flex:1 1 auto}}";
        document.head.appendChild(st);
      }
      el = document.createElement("div");
      el.className = "bb-dl";
      el.innerHTML = '<div class="bb-dl-card" role="status" aria-live="polite"></div>';
      // Touches on the card must not reach the guest screen's own handlers underneath.
      ["pointerdown", "mousedown", "touchstart", "click"].forEach((t) => el.addEventListener(t, (e) => e.stopPropagation()));
      host.appendChild(el);
    }
    function steps(on) {   // 0 download, 1 unpack, 2 start
      const names = [cur && cur.update ? "Download the update" : "Download the image", "Unpack it on this device", "Start " + sysName];
      return '<ol class="bb-dl-steps">' + names.map((n, i) =>
        '<li class="' + (i < on ? "done" : i === on ? "on" : "") + '"><b>' + (i < on ? "✓" : i === on ? "" : i + 1) + "</b>" + escH(n) + "</li>").join("") + "</ol>";
    }
    function head(sub) {
      return '<div class="bb-dl-hd"><div class="bb-dl-ic">' + (g.android ? "🤖" : g.gui ? "🖥️" : "🐧") + '</div><div><div class="bb-dl-t">' +
        escH(cur && cur.update ? "Updating " + sysName : "Getting " + sysName + " ready") + '</div><div class="bb-dl-st">' + escH(sub) + "</div></div></div>";
    }
    function paint(step, sub, hint, cancelLabel) {
      ensure();
      el.firstChild.innerHTML = head(sub) +
        '<div class="bb-dl-row"><span class="bb-dl-pct" id="bbdl-pct">0%</span><span class="bb-dl-amt" id="bbdl-amt"></span></div>' +
        '<div class="bb-dl-bar wait" id="bbdl-bar"><i></i></div><div class="bb-dl-eta" id="bbdl-eta">' + (step ? "Unpacking…" : "Connecting…") + '</div>' +
        steps(step) + '<div class="bb-dl-hint">' + escH(hint) + "</div>" +
        '<div class="bb-dl-btns"><button class="bb-dl-btn" id="bbdl-cancel">' + escH(cancelLabel) + "</button></div>";
      el.querySelector("#bbdl-cancel").onclick = (ev) => {
        ev.currentTarget.disabled = true;
        try { hooks.onCancel && hooks.onCancel(cur && cur.step === 0 ? cur.name : null); } catch (e) {}
      };
    }
    function set(received, total, unit) {
      if (!el) return;
      const pctEl = el.querySelector("#bbdl-pct"), bar = el.querySelector("#bbdl-bar"), amt = el.querySelector("#bbdl-amt"), eta = el.querySelector("#bbdl-eta");
      if (!pctEl) return;
      const known = total > 0, pct = known ? Math.min(100, Math.floor(received / total * 100)) : 0;
      bar.classList.toggle("wait", !known || received <= 0);
      if (known) bar.firstChild.style.width = pct + "%";
      pctEl.textContent = known ? pct + "%" : size(received);
      // (unpacking reports compressed bytes read: a percentage, not an amount anyone can relate to)
      amt.textContent = known && unit !== "disk" ? size(received) + " of " + size(total) : "";
      // speed over the last ~6 s, so the time left settles instead of jumping with every burst
      const now = Date.now();
      samples.push([now, received]);
      while (samples.length > 2 && now - samples[0][0] > 6000) samples.shift();
      const dt = (now - samples[0][0]) / 1000, rate = dt >= 1 ? (received - samples[0][1]) / dt : 0;
      if (rate > 0) {
        const left = known ? (total - received) / rate : 0;
        eta.textContent = (unit === "disk" ? "" : (rate / 1e6 >= 10 ? Math.round(rate / 1e6) : (rate / 1e6).toFixed(1)) + " MB/s · ") +
          (known ? (left < 5 ? "almost done" : dur(left) + " left") : "");
      } else if (received > 0 && dt >= 4) eta.textContent = "Waiting for data…";
    }
    return {
      // f: { name, size (bytes), update: version or 0, rawSize }
      download(f) {
        cur = { step: 0, name: f.name, update: f.update || 0 }; samples = [];
        paint(0, (f.update ? "Version " + f.update + " · " : "One-time download · ") + size(f.size || 0),
          "Keep Bootbox open until it finishes. The image stays on this device, so the next start needs no download.", "Cancel");
      },
      downloadProgress(received, total) { if (cur && cur.step === 0) set(received, total, "net"); },
      prepare(f) {
        cur = { step: 1, name: f.name, update: (cur && cur.update) || f.update || 0 }; samples = [];
        paint(1, "Unpacking the image" + (f.rawSize ? " · " + size(f.rawSize) + " on this device" : ""),
          "Keep Bootbox open. This runs once; later starts read the image straight from storage.", "‹ Boot menu");
      },
      prepareProgress(received, total) { if (cur && cur.step === 1) set(received, total, "disk"); },
      // Not enough room / failed: resolves true for "try again", false when the user leaves.
      fail(title, text, detail, tryLabel) {
        ensure();
        el.firstChild.innerHTML = head("Not finished") +
          '<div class="bb-dl-err"><b>' + escH(title) + "</b>" + escH(text) + (detail ? "<small>" + escH(detail) + "</small>" : "") + "</div>" +
          '<div class="bb-dl-btns"><button class="bb-dl-btn" id="bbdl-back">‹ Boot menu</button><button class="bb-dl-btn pri" id="bbdl-retry">' + escH(tryLabel || "Try again") + "</button></div>";
        return new Promise((resolve) => {
          failResolve = resolve;
          el.querySelector("#bbdl-retry").onclick = () => { failResolve = null; resolve(true); };
          el.querySelector("#bbdl-back").onclick = () => { failResolve = null; resolve(false); try { hooks.onCancel && hooks.onCancel(null); } catch (e) {} };
        });
      },
      shown() { return !!el; },
      close() { if (el) { try { el.remove(); } catch (e) {} el = null; } cur = null; if (failResolve) { const r = failResolve; failResolve = null; r(false); } },
    };
  }
  // Why a download failed, in words a person can act on. Returns [title, text].
  function downloadFailText(msg) {
    const m = String(msg || "");
    if ((typeof navigator !== "undefined" && navigator.onLine === false) || /offline|internet connection|network connection|not connected|could not be found|hostname/i.test(m))
      return ["No internet connection", "The image is downloaded once from GitHub. Connect to Wi-Fi or mobile data, then try again."];
    if (/timed out|connection was lost|lost/i.test(m)) return ["The connection dropped", "The download stopped part-way. Check the connection and try again."];
    if (/HTTP 4\d\d|HTTP 5\d\d/.test(m)) return ["The server refused the download", "GitHub did not hand out the image (it may be limiting downloads for a while). Try again in a few minutes."];
    if (/size mismatch/i.test(m)) return ["The download arrived incomplete", "The file did not match its expected size and was thrown away. Try again."];
    if (/space|No space|ENOSPC|disk|volume/i.test(m)) return ["Not enough free space", "There was no room to store the image. Free up space on this device (UEFI Setup › Storage lists what Bootbox keeps), then try again."];
    return ["The download did not finish", "Something stopped it. Try again."];
  }

  // Make one pack file present and expanded. strict: an updated pack must end up expanded (it is served raw).
  async function fetchPackFile(f, g, status, setState, strict, verb, ui, update) {
    const raw = /\.data\.gz$/.test(f.name) ? rawName(f.name) : null;   // guest packs only
    if (raw) {
      try { if (await expandPack(f.name, raw, g, status, ui)) return; }   // expanded already (or just now)
      catch (e) { if (strict) throw e; console.warn("pack expand failed; using the compressed pack:", e); return; }
    }
    // Room for it? The compressed file and the unpacked image are both on the device for a moment.
    // (Skipped when the file is already here; the user may go ahead anyway - iOS's figure is cautious.)
    const rawSize = f.rawSize || +((/-(\d{6,})\.data\.gz$/.exec(f.name) || [])[1] || 0);
    if (ui && f.size && !(await importNames()).includes(f.name)) {
      let free = 0;
      try { const r = await Bridge.call("system", "storage", {}); free = +((r && r.free) || (r && r.result && r.result.free) || 0); } catch (e) {}
      const need = f.size + rawSize + 150e6;
      if (free > 0 && free < need) {
        const gb = (b) => (b / 1e9).toFixed(1) + " GB";
        const go = await ui.fail("Not enough free space", "This needs about " + gb(need) + " while it is set up (" + gb(rawSize || f.size) +
          " afterwards); " + gb(free) + " is free. Free up space on this device — UEFI Setup › Storage lists what Bootbox keeps.", "", "Download anyway");
        if (!go) throw new Error("cancelled");
      }
    }
    try { if (setState) setState(verb ? "Updating…" : "Downloading…"); } catch (e) {}
    const label = g.android ? "Android image" : "Linux image";
    try { if (ui) ui.download({ name: f.name, size: f.size || (f.mb || 0) * 1e6, update: update || 0, rawSize }); } catch (e) {}
    let last = -1;
    await nativeDownload(f.url, f.name, f.size || 0, (p) => {
      try { if (ui) ui.downloadProgress(p.received, p.total > 0 ? p.total : (f.size || 0)); } catch (e) {}
      const mb = (p.received / 1048576) | 0;
      const pct = p.total > 0 ? (Math.round(p.received / p.total * 100) + "% ") : "";
      if (mb === last) return;
      last = mb;
      status.textContent = (verb || "Downloading " + label + " (one-time, ~" + f.mb + " MB)… ") + pct + mb + " MB";
    });
    if (raw) {
      let ok = false;
      try { ok = await expandPack(f.name, raw, g, status, ui); }
      catch (e) { if (strict) throw e; console.warn("pack expand failed; using the compressed pack:", e); return; }
      if (strict && !ok) throw new Error("the downloaded image could not be prepared");
    }
  }

  // Ensure the guest's image is on the device before booting. Sets g._pack to the updated image in use
  // (null = the built-in one). opt.noUpdate: don't start a download when some version is already here
  // (auto-boot of an unattended iPad).
  async function ensureRootfs(g, status, setState, opt) {
    const cfg = ROOTFS_REMOTE[g && g.base];
    if (g) g._pack = null;
    if (!cfg) return;
    if (!window.Bridge || typeof Bridge.call !== "function") return;
    const noUpdate = !!(opt && opt.noUpdate), ui = (opt && opt.ui) || null;
    let choices = [];
    if (g.pack && onBridge()) {
      if (!noUpdate) await Promise.race([refreshPackIndex(), new Promise((r) => setTimeout(r, 6000))]);
      choices = packChoices(g);
    }
    if (choices.length > 1) {
      const have = await importNames();
      const here = (e) => have.includes(rawName(e.name)) || (e.builtin && have.includes(e.name));
      for (let i = 0; i < choices.length - 1; i++) {
        const e = choices[i];
        const fallback = choices.slice(i + 1).some(here);
        if (noUpdate && !here(e) && fallback) continue;
        const mb = e.mb || Math.round(e.size / 1e6);
        const what = (g.android ? "Android" : "Linux") + " image";
        try {
          await fetchPackFile({ url: e.url, name: e.name, size: e.size, mb, rawSize: e.rawSize }, g, status, setState, true,
            here(e) ? null : (fallback ? "Updating the " + what + " to version " + e.v : "Downloading the " + what) + " (~" + mb + " MB)… ",
            ui, fallback ? e.v : 0);
        } catch (err) {
          if ((err && err.message) === "cancelled") throw err;
          console.warn("guest update to v" + e.v + " failed:", err);
          try { status.textContent = "Couldn't get version " + e.v + " (" + ((err && err.message) || err) + ") — starting the installed one."; } catch (e2) {}
          continue;
        }
        g._pack = e;
        try { localStorage.setItem(LS_PACK_GOOD + g.pack.key, JSON.stringify(e)); } catch (e2) {}
        break;
      }
    }
    if (!g._pack) {
      for (const f of cfg.files) await fetchPackFile(f, g, status, setState, !!f.files, null, ui, 0);   // (aarch64 = engine + rootfs)
      if (cfg.files[0].files) g._pack = cfg.files[0];   // an image with its own file table (not the one load.js was built with)
      if (g.pack) { try { localStorage.removeItem(LS_PACK_GOOD + g.pack.key); } catch (e) {} }
    }
    for (const n of cfg.replaces || []) for (const x of [n, rawName(n)]) { try { await Bridge.call("binary", "delete", { name: x }); } catch (e2) {} }
    // The other versions of this guest are dead weight now (0.4-2.3 GB each).
    if (choices.length > 1) {
      const keep = g._pack ? g._pack.name : cfg.files[0].name;
      for (const e of choices) {
        if (e.name === keep) continue;
        for (const n of [e.name, rawName(e.name)]) { try { await Bridge.call("binary", "delete", { name: n }); } catch (e2) {} }
      }
    }
  }

  // Direct-display desktop size, shaped like the guest pane so the desktop fills it instead of sitting
  // between bars. Sideways: 768 high, 1024..1440 wide. Upright (iPhone, an iPad held upright): 928 wide
  // (the image's terminal windows are up to ~900 wide; at 768 they hung off the right edge), 1024..1648
  // high - a sideways desktop there used only the middle third of the screen. Multiples of 8.
  function directSize() {
    try {
      let w = window.innerWidth, h = window.innerHeight - 96;   // (less the key bar and the status line)
      const pane = document.getElementById("screen_container");   // the real pane, unless a keyboard has it squeezed right now
      if (pane && pane.clientWidth && pane.clientHeight > window.innerHeight * 0.6 && !document.documentElement.classList.contains("bb-osk")) { w = pane.clientWidth; h = pane.clientHeight; }
      if (!(w > 0 && h > 0)) return [1024, 768];
      if (w >= h) return [Math.max(1024, Math.min(1440, Math.round(768 * w / h / 8) * 8)), 768];
      return [928, Math.max(1024, Math.min(1648, Math.round(928 * h / w / 8) * 8))];
    } catch (e) { return [1024, 768]; }
  }

  // Fetch + gunzip a bundled .gz into an ArrayBuffer (for instant-boot snapshots).
  async function fetchGunzip(url) {
    const resp = await fetch(url);
    if (!resp.ok) throw new Error("state fetch failed");
    if (typeof DecompressionStream !== "undefined") {
      const ds = new DecompressionStream("gzip");
      return await new Response(resp.body.pipeThrough(ds)).arrayBuffer();
    }
    return await resp.arrayBuffer(); // assume already raw
  }
  const CFG = "/Apps/.emulator.json";
  let cachedPerf = null; // device emulation-speed benchmark (run once)

  function cfg() { try { return JSON.parse(VFS.read(CFG) || "{}"); } catch (e) { return {}; } }
  function setCfg(c) { VFS.write(CFG, JSON.stringify(Object.assign(cfg(), c))); }

  // When the app is served from the loopback HTTP server (http://127.0.0.1), fetch
  // VM images SAME-ORIGIN — LocalServer serves /vmres/<…> with HTTP range support,
  // so there is no cross-origin CORS hiding the Content-Range header, which is what
  // breaks v86's async streaming ("Range: bytes=… header not supported (Got '')").
  // Falls back to the vmres:// custom scheme when not on http (e.g. app:// origin).
  function resolveVmres(url) {
    if (typeof url === "string" && url.indexOf("vmres://") === 0 && location.protocol === "http:") {
      return location.origin + "/vmres/" + url.slice(8);
    }
    return url;
  }

  // Touch-as-mouse for v86 on iPad: the guest pointer goes WHERE THE FINGER IS. Tap = left click
  // (+ summon the keyboard), press & drag = drag, two-finger tap = right click, two-finger drag =
  // wheel. A Magic Keyboard trackpad / mouse drives the same absolute pointer.
  //
  // v86 only has a RELATIVE PS/2 mouse, so "put the cursor at (x, y)" = slam it into the top-left
  // corner, then move by known amounts. Two guest facts make naive deltas land wrong (measured on
  // Win98 in the simulator, 2026-10):
  //   1. Windows drops a PS/2 packet that arrives while it is still handling the previous one, and
  //      v86 delivers everything sent in one JS turn back-to-back in guest time: of a burst only the
  //      FIRST packet counted. The old code sent the corner slam + the move + the button press in one
  //      burst — taps landed near the corner and presses vanished ("cannot click"). So packets go out
  //      one per guest time slice from a queue (pump() runs inside v86's tick, once the guest has
  //      drained the previous packet).
  //   2. Windows accelerates: a packet bigger than MouseThreshold1 moves 2x (4x past Threshold2), per
  //      the user's mouse settings (this Win98 image: 1-2 px -> 1:1, 3..127 px -> 2x). So a one-time
  //      calibration measures what each packet size really moves — it finds the cursor by diffing
  //      the top rows of the framebuffer — and moves are composed from those measured sizes (cached
  //      per disk image; one probe re-checks it each session).
  // A packet axis is 9-bit (-256..255), so every packet stays within +-127.
  function installV86TouchMouse(emulator, opts) {
    opts = opts || {};
    const container = opts.container || document.getElementById(opts.containerId || "screen_container");
    if (!container || !emulator || !emulator.bus) return;
    const kbd = opts.keyboardInput || null;
    const statusEl = opts.status || null;
    const bus = emulator.bus;
    const TAP_TOL = 10, TAP_MS = 250;
    const say = (t, ms) => { if (!statusEl) return; try { statusEl._hold = nowMs() + (ms || 4000); statusEl.textContent = t; } catch (e) {} };

    // v86 internals (guarded: without them we fall back to timer pacing).
    const v86 = () => { try { return emulator.v86 || null; } catch (e) { return null; } };
    const ps2 = () => { try { return emulator.v86.cpu.devices.ps2; } catch (e) { return null; } };
    const screenCanvas = () => container.querySelector(":scope > canvas");
    // v86's own mouse adapter would ALSO turn touch/trackpad motion into relative deltas (and send
    // its own unpaced clicks/wheel) — double movement. All pointer input is driven from here.
    try { emulator.mouse_set_status(false); } catch (e) {}
    try { if (emulator.mouse_adapter) Object.defineProperty(emulator.mouse_adapter, "is_running", { get() { return false; }, set() {}, configurable: true }); } catch (e) {}

    // ---- paced packet queue ----
    // ops: {k:"slam"} corner-home | {k:"go",x,y} chase a guest pixel | {k:"btn",b:[l,m,r]} |
    //      {k:"wheel",d} | {k:"raw",dx,dy} | {k:"fn",f} callback once everything before it is sent.
    const ops = [];
    let cur = null;                 // believed guest cursor position (guest px); null = unknown
    let lastSentTick = -1, tick = 0, lastSentMs = 0, hooked = false, kickTimer = 0, lastDownMs = -1e9, homedMs = -1e9;
    const size = () => { const cv = screenCanvas(); return cv && cv.width ? [cv.width, cv.height] : [800, 600]; };
    const send = (dx, dy) => { try { bus.send("mouse-delta", [dx, dy]); } catch (e) {} };
    function step() {
      const p = ps2();
      if (p && p.mouse_buffer && p.mouse_buffer.length) return;    // guest hasn't read the last packet yet
      while (ops.length) {
        const op = ops[0];
        if (op.k === "fn") { ops.shift(); try { op.f(); } catch (e) {} continue; }
        if (op.k === "go") {
          if (ops[1] && ops[1].k === "go") { ops.shift(); continue; }      // only the latest target matters
          if (!cur) { ops.unshift({ k: "slam" }); continue; }
          const [w, h] = size();
          const tx = Math.max(0, Math.min(w - 1, Math.round(op.x))), ty = Math.max(0, Math.min(h - 1, Math.round(op.y)));
          // One axis per packet (Windows accelerates on the larger axis, so mixing them would skew
          // the smaller one). A remainder no packet can make (e.g. 1 px when 1 px moves 2) is dropped.
          const mx = tx !== cur.x ? pick(tx - cur.x) : null;
          if (mx) { send(mx[0], 0); cur.x += mx[1]; return true; }
          cur.x = tx;
          const my = ty !== cur.y ? pick(ty - cur.y) : null;
          if (my) { send(0, -my[0]); cur.y += my[1]; return true; }      // v86: +dy = up
          cur.y = ty;
          ops.shift();
          continue;
        }
        if (op.k === "slam") {
          if (op.n === undefined) { const [w, h] = size(); op.n = Math.ceil((Math.max(w, h) + 64) / 100); }
          send(-100, 100);
          if (--op.n <= 0) { ops.shift(); cur = { x: 0, y: 0 }; homedMs = nowMs(); }
          return true;
        }
        if (op.k === "btn") {
          // Hold a press >= 80 ms before releasing: Windows 2000 ignores a down/up that arrive in
          // back-to-back slices (the button just takes focus), and a quick tap is shorter than that
          // once the press has waited behind the cursor move.
          const isDown = op.b[0] || op.b[1] || op.b[2];
          if (!isDown && nowMs() - lastDownMs < 80) return false;
          ops.shift();
          try { bus.send("mouse-click", op.b); } catch (e) {}
          if (isDown) lastDownMs = nowMs();
          return true;
        }
        ops.shift();
        if (op.k === "wheel") { try { bus.send("mouse-wheel", [op.d, 0]); } catch (e) {} return true; }
        if (op.k === "raw") { send(op.dx, op.dy); return true; }
      }
      return false;
    }
    // One packet per v86 tick (= one guest time slice), so the guest finishes handling a packet
    // before the next arrives. Hooked into v86's own loop; until that exists, a 6 ms timer paces.
    function hook() {
      if (hooked) return true;
      const g = v86();
      if (!g || typeof g.do_tick !== "function") return false;
      const orig = g.do_tick;
      g.do_tick = function () {
        tick++;
        // >= 1 whole guest slice AND >= 3 ms since the last packet (natural ticks are ~3.5 ms on an
        // idle Win98 desktop; never force extra ticks — shorter slices = dropped packets again).
        if (ops.length && tick - lastSentTick >= 1 && nowMs() - lastSentMs >= 3 && step()) { lastSentTick = tick; lastSentMs = nowMs(); }
        return orig.apply(this, arguments);
      };
      hooked = true;
      return true;
    }
    function kick() {
      if (hook() || kickTimer) return;
      kickTimer = setTimeout(function k3() {
        kickTimer = 0;
        if (hook()) { kick(); return; }
        if (nowMs() - lastSentMs >= 6 && step()) lastSentMs = nowMs();
        if (ops.length) kickTimer = setTimeout(k3, 6);
      }, 6);
    }
    const push = (op) => { ops.push(op); kick(); };
    const done = () => new Promise((r) => push({ k: "fn", f: r }));

    // ---- acceleration curve: measured pairs [packet px, guest px moved], ascending ----
    let curve = [[1, 1], [2, 2]];   // safe until calibrated (small packets are 1:1 under any usual setting)
    let calibrated = false, calibrating = null, calibTries = 0, calibNote = "";
    // Cached per disk image in the emulator config (the app's persistent VFS — localStorage would
    // not survive a relaunch: LocalServer gets a new port, i.e. a new origin, every launch).
    const key = String(opts.key || "default").slice(-120);
    const savedCurves = () => { try { return cfg().v86curves || {}; } catch (e) { return {}; } };
    const saveCurve = (c) => { try { const all = savedCurves(); if (c) all[key] = c; else delete all[key]; setCfg({ v86curves: all }); } catch (e) {} };
    { const c = savedCurves()[key]; if (Array.isArray(c) && c.length >= 2) curve = c; }
    // Largest packet whose measured (or same-ratio interpolated) movement doesn't overshoot |e|.
    function pick(e) {
      const a = Math.abs(e), sg = e < 0 ? -1 : 1;
      let best = null;
      for (let i = 0; i < curve.length; i++) {
        const [p0, f0] = curve[i], r = f0 / p0;
        let p1 = p0;   // extend through following points with the same ratio (Windows' curve is stepwise)
        for (let j = i + 1; j < curve.length && Math.abs(curve[j][1] / curve[j][0] - r) < 1e-6; j++) p1 = curve[j][0];
        const p = Math.min(p1, Math.floor(a / r + 1e-9));
        if (p >= p0) { const mv = Math.round(r * p); if (mv > 0 && (!best || mv > best[1])) best = [p, mv]; }
      }
      return best ? [sg * best[0], sg * best[1]] : null;
    }
    // Find the cursor: probe moves along the top edge. Diff the top rows of the framebuffer just
    // before (cursor in the corner, columns [0, cw)) and just after the probe (cursor at [f, f+cw)):
    // the rightmost changed column is f + cw - 1. cw (the cursor's width) comes from a probe big
    // enough that the two cursor images don't touch. Before/after are ~0.1 s apart, so desktop
    // changes (an icon getting selected, the clock) don't leak into the measurement.
    const ROWS = 16;
    function strip() {
      const cv = screenCanvas(); if (!cv || !cv.width) return null;
      // Copy the guest framebuffer to the canvas now: v86 otherwise paints on animation frames, and
      // WebKit pauses those briefly (e.g. while the iPad keyboard comes up after a tap) — two equal
      // stale frames then looked "settled" and the probe saw no cursor at all.
      try { const sa = emulator.screen_adapter; if (sa && typeof sa.update_graphical === "function") sa.update_graphical(); } catch (e) {}
      try { return { w: cv.width, d: cv.getContext("2d").getImageData(0, 0, cv.width, ROWS).data }; } catch (e) { return null; }
    }
    function changedCols(a, b) {   // per column: does any of the top rows differ?
      if (!a || !b || a.w !== b.w) return null;
      const out = new Uint8Array(a.w);
      for (let x = 0; x < a.w; x++) for (let y = 0; y < ROWS; y++) {
        const i = (y * a.w + x) * 4;
        if (Math.abs(a.d[i] - b.d[i]) + Math.abs(a.d[i + 1] - b.d[i + 1]) + Math.abs(a.d[i + 2] - b.d[i + 2]) > 24) { out[x] = 1; break; }
      }
      return out;
    }
    const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
    async function settled() {      // the strip once the guest has redrawn (two equal reads in a row)
      for (let i = 0; i < 50; i++) { const p = ps2(); if (!p || !p.mouse_buffer || !p.mouse_buffer.length) break; await sleep(4); }
      await sleep(90);              // guest handles the packet, Windows redraws, v86 paints (next frame)
      let prev = strip();
      for (let i = 0; i < 15; i++) {
        await sleep(35);
        const s2 = strip(), c = changedCols(prev, s2);
        if (c && c.indexOf(1) < 0) return s2;
        prev = s2;
      }
      return prev;
    }
    let cw = 0;
    async function probe(px) {      // -> [movement of a +px packet, or -1; changed columns]
      push({ k: "slam" }); await done();
      const a = await settled();
      push({ k: "raw", dx: px, dy: 0 }); await done();
      const b = await settled();
      cur = null;
      const c = changedCols(a, b);
      if (!c) return [-1, null];
      const R = c.lastIndexOf(1);
      if (R < 0 || !cw) return [-1, c];
      return [R - (cw - 1), c];
    }
    async function calibrate() {
      const [w] = size();
      if (w < 320) { calibNote = "no desktop (" + w + " px wide)"; return false; }   // text mode / no desktop yet
      say("Calibrating touch → Windows pointer (one-time)…", 6000);
      // Cursor width: a 32 px probe moves 32..128 px, clear of a ~11 px arrow -> two runs of
      // changed columns; the first run (from column 0) is the cursor that left the corner.
      const c32 = (await probe(32))[1];
      if (!c32 || !c32[0]) {
        calibNote = "no cursor in the corner (" + (c32 ? "changed columns " + c32.reduce((n, v) => n + v, 0) + ", first " + c32.indexOf(1) + ", last " + c32.lastIndexOf(1) : "no frame") + ")";
        return false;
      }
      let k = 0; while (k < c32.length && c32[k]) k++;
      if (k < 4 || k > 40 || c32.indexOf(1, k) < 0) { calibNote = "cursor width " + k; return false; }
      cw = k;
      // Re-check a cached curve with one probe; otherwise measure the whole curve.
      if (curve.length > 2) {
        const want = curve.find((c) => c[0] === 64);
        if (want && Math.abs((await probe(64))[0] - want[1]) <= 1) return true;
      }
      const sizes = [1, 2, 3, 4, 5, 6, 8, 12, 16, 24, 32, 64, 100, 127], got = [];
      for (const p of sizes) {
        const mv = (await probe(p))[0];
        if (mv <= 0) { if (p <= 2) { calibNote = "probe " + p + " not seen"; return false; } break; }
        if (got.length && mv < got[got.length - 1][1]) { calibNote = "not monotonic " + JSON.stringify(got.concat([[p, mv]])); return false; }
        got.push([p, mv]);
        if (mv >= w - 2 * cw) break;                                   // can't measure any further
      }
      if (got.length < 3 || got[0][1] < 1) { calibNote = "too few points " + JSON.stringify(got); return false; }
      curve = got;
      saveCurve(curve);
      return true;
    }
    let calibLast = -1e9;
    function ensureCalibrated() {
      // Retry a failed calibration on a later touch (e.g. it ran while Windows still showed the
      // animated "starting up" cursor) — at most every 8 s, 6 tries. Until then the safe curve
      // (1-2 px packets) still lands taps exactly, just slower.
      if (calibrated || calibrating || calibTries >= 6 || nowMs() - calibLast < 8000) return;
      calibTries++; calibLast = nowMs();
      calibrating = calibrate().then((ok) => {
        calibrated = ok; calibrating = null; cur = null;
        try { console.log("[pointer] calibration " + (ok ? "ok " + JSON.stringify(curve) : "failed: " + calibNote)); } catch (e) {}
        if (ok) say("Pointer calibrated — taps land where you touch.", 2500);
      }, () => { calibrating = null; cur = null; });
    }
    // Queue input behind a running calibration (it owns the pointer while it measures).
    let pending = [];
    function input(list) {
      if (calibrating) { pending = pending.concat(list); calibrating.then(() => { const l = pending; pending = []; l.forEach(push); }); return; }
      list.forEach(push);
    }

    // Map a client point to the guest pixel under it; the canvas is object-fit:contain, so the
    // letterbox bars are excluded.
    const mapGuest = (clientX, clientY) => {
      const cv = screenCanvas();
      if (!cv || !cv.width || !cv.height) return null;
      const r = cv.getBoundingClientRect();
      if (!r.width || !r.height) return null;
      const scale = Math.min(r.width / cv.width, r.height / cv.height);
      return [
        Math.max(0, Math.min(cv.width - 1, (clientX - (r.left + (r.width - cv.width * scale) / 2)) / scale)),
        Math.max(0, Math.min(cv.height - 1, (clientY - (r.top + (r.height - cv.height * scale) / 2)) / scale)),
      ];
    };
    // fresh: re-home through the corner first (kills any drift) — unless that happened in the last
    // 3 s with a measured curve, so a quick double-tap clicks twice in place (a real double-click).
    const goTo = (clientX, clientY, fresh) => {
      const g = mapGuest(clientX, clientY); if (!g) return [];
      const home = fresh && !(calibrated && cur && nowMs() - homedMs < 3000);
      return home ? [{ k: "slam" }, { k: "go", x: g[0], y: g[1] }] : [{ k: "go", x: g[0], y: g[1] }];
    };
    const BTN_UP = { k: "btn", b: [false, false, false] }, LEFT_DOWN = { k: "btn", b: [true, false, false] };
    const RIGHT_CLICK = [{ k: "btn", b: [false, false, true] }, BTN_UP];

    let active = false, moved = false, twoFinger = false, scrolled = false, down = false;
    let startX = 0, startY = 0, startT = 0, scrollY = 0;
    const refocusKbd = () => { if (kbd && document.activeElement !== kbd) { try { kbd.focus({ preventScroll: true }); } catch (e) { try { kbd.focus(); } catch (e2) {} } } };
    const twoAvg = (e) => [(e.touches[0].clientX + e.touches[1].clientX) / 2, (e.touches[0].clientY + e.touches[1].clientY) / 2];
    container.addEventListener("touchstart", (e) => {
      if (kbd && e.target === kbd) return; e.preventDefault();
      ensureCalibrated();
      if (e.touches.length >= 2) {                       // two fingers = scroll / right-click (never a left press)
        twoFinger = true; scrolled = false;
        const m = twoAvg(e); scrollY = m[1];
        const l = goTo(m[0], m[1], false);
        if (down) { l.unshift(BTN_UP); down = false; }   // cancel the one-finger press the 2nd finger interrupts
        input(l);                                        // cursor under the fingers so the wheel scrolls THAT content
        return;
      }
      const t = e.touches[0]; startX = t.clientX; startY = t.clientY; startT = nowMs();
      active = true; moved = false; twoFinger = false; scrolled = false;
      // Direct touch: the finger IS the pointer — home, go under it, press. Moving then drags;
      // a quick lift is a click.
      input(goTo(t.clientX, t.clientY, true).concat([LEFT_DOWN])); down = true;
    }, { passive: false });
    container.addEventListener("touchmove", (e) => {
      if (kbd && e.target === kbd) return; e.preventDefault();
      if (e.touches.length >= 2) {                       // two-finger drag => mouse wheel
        twoFinger = true;
        const y = twoAvg(e)[1]; const STEP = 16; const n = ((y - scrollY) / STEP) | 0;
        if (n) { const l = []; for (let i = 0; i < Math.abs(n); i++) l.push({ k: "wheel", d: n > 0 ? -1 : 1 }); input(l); scrollY += n * STEP; scrolled = true; }
        return;
      }
      if (!active) return;
      const t = e.touches[0];
      if (Math.abs(t.clientX - startX) > TAP_TOL || Math.abs(t.clientY - startY) > TAP_TOL) moved = true;
      input(goTo(t.clientX, t.clientY, false));          // drag: the cursor chases the finger (button held)
    }, { passive: false });
    const endSeq = () => {
      if (!active && !twoFinger) return;
      const wasTwo = twoFinger, wasScroll = scrolled, wasTap = !moved && (nowMs() - startT) <= TAP_MS;
      if (down) { input([BTN_UP]); down = false; }       // release (ends a click or a drag)
      active = false; twoFinger = false; scrolled = false;
      if (wasTwo) { if (!wasScroll) input(RIGHT_CLICK); return; }   // two-finger tap (no scroll) = right-click
      if (wasTap) refocusKbd();
    };
    container.addEventListener("touchend", (e) => { if (kbd && e.target === kbd) return; e.preventDefault(); if (e.touches.length === 0) endSeq(); }, { passive: false });
    container.addEventListener("touchcancel", () => { if (down) input([BTN_UP]); active = false; down = false; twoFinger = false; scrolled = false; }, { passive: false });

    // --- Trackpad / hardware mouse. iPad may deliver it as POINTER events (pointerType "mouse") or
    // plain MOUSE events depending on the WKWebView, so drive off both, deduped (the mouse path
    // skips while pointer events are arriving). Finger touches are pointerType "touch" (ignored here;
    // their compat mouse events are suppressed by the touch handlers' preventDefault).
    let lastPtr = 0, homed = false;
    const ptrMouse = (e) => e.pointerType && e.pointerType !== "touch";
    const hover = (x, y) => { input(goTo(x, y, !homed)); homed = true; };
    const press = (e) => {
      ensureCalibrated();
      if (e.button === 2) input(goTo(e.clientX, e.clientY, true).concat(RIGHT_CLICK));
      else { input(goTo(e.clientX, e.clientY, true).concat([LEFT_DOWN])); down = true; refocusKbd(); }
      homed = true;
    };
    const release = (e) => { if (e.button !== 2 && down) { input([BTN_UP]); down = false; } };
    container.addEventListener("pointermove", (e) => { if (!ptrMouse(e)) return; lastPtr = nowMs(); hover(e.clientX, e.clientY); });
    container.addEventListener("pointerdown", (e) => { if (!ptrMouse(e)) return; lastPtr = nowMs(); e.preventDefault(); press(e); });
    container.addEventListener("pointerup", (e) => { if (!ptrMouse(e)) return; lastPtr = nowMs(); release(e); });
    container.addEventListener("pointerleave", (e) => { if (!ptrMouse(e)) return; homed = false; });
    const stale = () => nowMs() - lastPtr > 600;   // no pointer event is currently handling it
    container.addEventListener("mousemove", (e) => { if (stale()) hover(e.clientX, e.clientY); });
    container.addEventListener("mousedown", (e) => { if (!stale()) return; e.preventDefault(); press(e); });
    container.addEventListener("mouseup", (e) => { if (stale()) release(e); });
    container.addEventListener("wheel", (e) => {   // trackpad two-finger scroll
      e.preventDefault();
      const n = Math.max(-3, Math.min(3, Math.round(e.deltaY / 40))) || (e.deltaY ? (e.deltaY > 0 ? 1 : -1) : 0);
      if (n) { const l = []; for (let i = 0; i < Math.abs(n); i++) l.push({ k: "wheel", d: n > 0 ? -1 : 1 }); input(l); }   // v86: +1 = wheel up
    }, { passive: false });
    container.addEventListener("contextmenu", (e) => e.preventDefault());
    try { window.__bbPointer = { ops, curve: () => curve, cur: () => cur, reset: () => { calibrated = false; calibTries = 0; calibLast = -1e9; }, calibrate: () => { calibrated = false; calibTries = 0; calibLast = -1e9; saveCurve(null); curve = [[1, 1], [2, 2]]; ensureCalibrated(); return calibrating; } }; } catch (e) {}
  }
  // CPU features (UEFI Setup › CPU, see biosCpuFlags): XSAVEOPT is required with XSAVE - with XSAVE alone this
  // guest kernel hangs before its first log line (reproduced in native QEMU 8.2 too). The AVX/AVX2/FMA/F16C/BMI
  // emulation was verified with a self-checking test (1.88 M results, 0 mismatches) in the wasm engine (1.1).
  // Android Shell (1.1): a terminal on the Android guest that stays usable while Android's own UI is slow.
  // Android draws every frame on the emulated CPU (seconds per screen on an iPad); a shell only moves text,
  // which the iPad draws. vendor/qemu/adbshell.js speaks adb to the guest's adbd through the in-app
  // netstack's /adb endpoint (c2w-src/iosnet). The ▤ Shell button on the Android screen opens the pane
  // over the display (Android keeps running behind it); keys go to the shell while it is open.
  // localStorage "bbNetBase" (dev/test only) points the guest network, display and shell at another netstack.
  const NET_BASE = (() => { try { return localStorage.getItem("bbNetBase") || "ws://127.0.0.1:8889"; } catch (e) { return "ws://127.0.0.1:8889"; } })();
  function loadScriptOnce(src) {
    return new Promise((res, rej) => {
      if (document.querySelector('script[data-bb-src="' + src + '"]')) return res();
      const sc = document.createElement("script"); sc.src = src; sc.dataset.bbSrc = src;
      sc.onload = () => res(); sc.onerror = () => rej(new Error("can't load " + src)); document.head.appendChild(sc);
    });
  }
  // Developer options on, without the seven taps on Settings > About phone > Build number (the row sits at
  // the very bottom of the list and every tap takes a moment on an emulated CPU - users could not get it
  // open). One adb command once Android's adbd answers; "Developer options" is then under Settings > System.
  // The setting is not in the snapshot, so it is applied on every start.
  // The same command gives Android its internet: the guest kernel has no policy routing, so Android never
  // installs a default route (every host was "unreachable"), and the clock still shows the snapshot's
  // capture time, which makes every HTTPS certificate look invalid. Route + today's time fix both.
  // It also ends two background tasks that made the first app starts take about twice the processor time:
  // Android compiles its apps ten minutes after boot (jobs 801 and 800), and the saved state is about that
  // old, so the compile began a minute into every start; and the image's own clock helper, which looks for a
  // new time every five seconds and has nothing left to do once the time and the route are set here.
  // The image has the KeyChain service switched off, and Android restarts itself when an app is removed without it:
  // it is switched on again.
  // First of all it renews Android's random numbers: every start continues the same saved state, and the kernel
  // would go on from it for up to five minutes. Fresh bytes from this device go into /dev/urandom, and RESEED, a
  // 173-byte ARM64 program, asks the kernel to use them now (ioctl RNDRESEEDCRNG).
  const RESEED = "f0VMRgIBAQAAAAAAAAAAAAIAtwABAAAAeAABAAAAAABAAAAAAAAAAAAAAAAAAAAAAAAAAEAAOAABAAAAAAAAAAEAAAAFAAAAAAAAAAAAAAAAAAEAAAAAAAAAAQAAAAAArQAAAAAAAACtAAAAAAAAAAAQAAAAAAAAYAyAkiEBABBCAIDSCAeA0gEAANThQIrSqAOA0gEAANSoC4DSAQAA1C9kZXYvdXJhbmRvbQA=";
  // The app command for the shell (app install FILE or ADDRESS, app list, app remove ...): a script and its small
  // downloader, written into Android's system folder, which is fresh at every start. Text for that command, or "".
  async function androidAppCommand() {
    const b64 = async (f) => {
      const r = await fetch("vendor/qemu/" + f); if (!r.ok) throw new Error(f + ": " + r.status);
      return btoa(Array.from(new Uint8Array(await r.arrayBuffer()), (c) => String.fromCharCode(c)).join(""));
    };
    try {
      const [sh, dex] = await Promise.all([b64("android-app.sh"), b64("android-fetch.dex")]);
      return "echo " + dex + " | base64 -d >/system/framework/bootbox-fetch.dex; echo " + sh + " | base64 -d >/system/bin/app; " +
        "chmod 644 /system/framework/bootbox-fetch.dex; chmod 755 /system/bin/app && echo bbapp-ok; ";
    } catch (e) { console.log("[dev] app command: " + ((e && e.message) || e)); return ""; }
  }
  function androidDeveloperOptions() {
    const seed = Array.from(crypto.getRandomValues(new Uint8Array(32)), (b) => b.toString(16).padStart(2, "0")).join("");
    let tries = 0, done = false, appCommand = null;
    const attempt = async () => {
      if (done || ++tries > 20) return;
      try { await loadScriptOnce("vendor/qemu/adbshell.js"); } catch (e) { console.log("[dev] " + e); return; }
      if (!window.BootboxAdb) { setTimeout(attempt, 3000); return; }
      if (appCommand === null) appCommand = await androidAppCommand();
      let out = "", s = null, ended = false, connected = false, timeSent = false;
      const dec = new TextDecoder();
      // one retry per attempt, whichever way it ends (closed, refused, or no answer at all: a connection
      // opened while Android is still resuming from its snapshot is never answered)
      const again = () => { if (ended) return; ended = true; try { s && s.close(); } catch (e) {} if (!done) setTimeout(attempt, connected ? 5000 : 500); };
      const command = "cd /data/local/tmp; echo " + seed + " >/dev/urandom; echo " + RESEED + " | base64 -d >.rs; chmod 700 .rs; ./.rs && echo bbseed-ok; rm .rs; " +
        appCommand + "ip route add default via 192.168.127.1 dev eth0 2>/dev/null; echo bbclock; read T && date @$T >/dev/null && echo bbtime-ok; " +
        "for j in 801 800; do cmd jobscheduler cancel android $j; done >/dev/null 2>&1; stop bootbox-clock; " +
        "pm enable com.android.keychain >/dev/null 2>&1; " +
        "settings put global development_settings_enabled 1 && echo bbdev-ok";
      const say = { "bbseed-ok": "random numbers renewed", "bbapp-ok": "app command in place", "bbtime-ok": "clock and network route set", "bbdev-ok": "developer options enabled" };
      s = window.BootboxAdb.open(NET_BASE + "/adb", { command,
        onStatus: (t) => { if (/^connected/.test(t)) { connected = true; console.log("[dev] Android answers (try " + tries + ")"); } },
        onData: (u8) => {
          out += dec.decode(u8);
          // the time is sent when Android is about to set it: a busy device can take many seconds to get there
          if (!timeSent && out.includes("bbclock")) { timeSent = true; s.write(Math.round(Date.now() / 1000) + "\n"); }
          for (const k in say) if (out.includes(k)) { console.log("[dev] Android: " + say[k] + " (try " + tries + ")"); delete say[k]; if (k === "bbdev-ok") done = true; }
        },
        onExit: () => again(),
      });
      if (!s) { again(); return; }
      setTimeout(() => { if (!connected) again(); }, 20000);      // adbd not up yet
      setTimeout(() => { if (!done) again(); }, 240000);         // connected but never finished (ending it stops the command, so not while it is only slow)
    };
    setTimeout(attempt, 500);   // (called once the screen is there)
  }

  function installAndroidShell(panel) {
    const gui = panel && panel.guiHost;
    if (!gui || gui.__bbShell) return;
    gui.__bbShell = true;
    const btn = document.createElement("button");
    btn.textContent = "▤ Shell";
    btn.title = "Android shell (root) - stays fast while Android's screen is busy";
    btn.style.cssText = "position:absolute;top:6px;right:52px;z-index:46;opacity:.9;padding:4px 10px;border-radius:6px;" +
      "border:1px solid #2f6bdb;background:#16263f;color:#dfe8f5;font:600 13px/1.2 -apple-system,system-ui,sans-serif;";
    const pane = document.createElement("div");
    pane.style.cssText = "position:absolute;left:0;right:0;top:34px;bottom:0;z-index:45;background:#0b0f1a;display:none;padding:4px 6px;box-sizing:border-box;";
    const host = document.createElement("div");
    host.style.cssText = "width:100%;height:100%;";
    pane.appendChild(host);
    gui.appendChild(pane); gui.appendChild(btn);
    let term = null, sess = null, open = false;
    const fit = () => {
      try {
        if (!term || !open) return;
        const ds = term._core && term._core._renderService && term._core._renderService.dimensions;
        const cw = ds && (ds.actualCellWidth || (ds.css && ds.css.cell && ds.css.cell.width));
        const ch = ds && (ds.actualCellHeight || (ds.css && ds.css.cell && ds.css.cell.height));
        if (!cw || !ch) return;
        const cols = Math.max(20, Math.floor((host.clientWidth - 2) / cw)), rows = Math.max(6, Math.floor(host.clientHeight / ch));
        if (cols !== term.cols || rows !== term.rows) { term.resize(cols, rows); if (sess) sess.resize(cols, rows); }
      } catch (e) {}
    };
    const dim = (t) => { try { term.write("\x1b[2m" + t + "\x1b[0m\r\n"); } catch (e) {} };
    const connect = () => {
      dim("[Android shell over adb - root in the Android guest. 'exit' closes it; Enter reconnects.]");
      sess = window.BootboxAdb.open(NET_BASE + "/adb", {
        cols: term.cols, rows: term.rows,
        onStatus: (t) => { dim("[" + t + "]"); if (/^connected/.test(t)) { try { term.write("\x1b[36mapp install\x1b[0m FILE or ADDRESS installs an app, \x1b[36mapp help\x1b[0m shows more.\r\n"); } catch (e) {} } },
        onData: (u8) => { try { term.write(u8); } catch (e) {} },
        onExit: () => { sess = null; dim("\r\n[shell closed - press Enter to open a new one]"); },
      });
    };
    const show = async (on) => {
      open = on;
      pane.style.display = on ? "block" : "none";
      btn.textContent = on ? "📱 Screen" : "▤ Shell";
      if (!on) { window.__q64Shell = Object.assign(window.__q64Shell || {}, { open: false }); return; }
      if (!term) {
        try { await loadScriptOnce("vendor/qemu/adbshell.js"); } catch (e) { host.textContent = String(e); return; }
        term = new Terminal({ fontSize: 14, theme: { background: "#0b0f1a" }, scrollback: 5000, cursorBlink: true });
        term.open(host);
        term.onData((d) => { if (sess) sess.write(d); else if (d === "\r") connect(); });
        try { new ResizeObserver(fit).observe(host); } catch (e) {}
        window.addEventListener("resize", fit);
        host.addEventListener("pointerdown", () => { try { term.focus(); } catch (e) {} });
        [0, 250, 900].forEach((t) => setTimeout(fit, t));
        setTimeout(connect, 300);
      }
      window.__q64Shell = { open: true, term, paste: (s) => { try { term.paste(s); } catch (e) {} }, contains: (el) => pane.contains(el) };
      setTimeout(fit, 50);
      try { term.focus(); } catch (e) {}
    };
    btn.onclick = (ev) => { ev.stopPropagation(); show(!open); };
    btn.addEventListener("pointerdown", (ev) => ev.stopPropagation(), true);
    pane.addEventListener("pointerdown", (ev) => ev.stopPropagation());   // taps in the shell never reach Android
  }

  // every x86 feature UEFI Setup offers (biosmenu.js CPU_FEATURES); the default, so one session runs
  // programs built for any of them
  const ALL_CPU_FEATURES = ["ssse3", "sse4.1", "sse4.2", "popcnt", "aes", "pclmulqdq", "sha-ni", "movbe", "abm",
    "bmi1", "bmi2", "adx", "rdseed", "avx", "avx2", "fma", "f16c"];
  function biosCfg() { try { return JSON.parse(VFS.read("/Apps/.bios.json") || "{}"); } catch (e) { return {}; } }
  // UEFI Setup › CPU: the x86 features the Linux guests get, as QEMU -cpu flags. Older builds stored only
  // an SSE3/AVX2 choice (isa), which is not carried over. AVX needs XSAVE + XSAVEOPT, or the guest kernel hangs.
  function biosCpuFlags() {
    const c = biosCfg();
    let f = Array.isArray(c.cpuFeatures) ? c.cpuFeatures : ALL_CPU_FEATURES;   // default: everything
    f = f.filter(x => /^[a-z0-9.\-]+$/.test(x) && x !== "xsave" && x !== "xsaveopt");
    if (!f.length) return undefined;
    if (f.includes("avx")) f = ["xsave", "xsaveopt"].concat(f);
    return f.map(x => "+" + x).join(",");
  }
  // UEFI Setup › Advanced › Linux Kernel: words added to the Linux guests' kernel command line.
  // Extra kernel parameters (UEFI Setup › Advanced › Linux Kernel). The guest boots
  // "... init=/sbin/tini -- /sbin/init": a bare word the kernel doesn't know is handed to init, and tini
  // would try to RUN it - so bare words must be known kernel flags. init/root/console/-- would take the
  // boot away from Bootbox's own setup. Returns { keep, dropped } (word lists).
  const KERNEL_FLAGS = ["nokaslr", "nosmp", "nosmt", "noapic", "nolapic", "nox2apic", "nopti", "nospectre_v1", "nospectre_v2",
    "nospec_store_bypass_disable", "noibrs", "noibpb", "debug", "ignore_loglevel", "initcall_debug", "quiet", "nohlt",
    "nomodeset", "norandmaps", "nopat", "noautogroup", "nosoftlockup", "nowatchdog", "noefi", "earlyprintk"];
  const KERNEL_BLOCKED = ["init", "rdinit", "root", "rootfstype", "console", "qemu_mode"];
  function kernelWords(str) {
    const keep = [], dropped = [];
    String(str || "").replace(/[^a-zA-Z0-9_.,=\- ]/g, "").split(/\s+/).filter(Boolean).forEach(w => {
      const m = /^([a-zA-Z0-9_.\-]+)(=[a-zA-Z0-9_.,\-]*)?$/.exec(w), key = m ? m[1].toLowerCase() : "";
      const ok = m && !key.startsWith("-") && !KERNEL_BLOCKED.includes(key) && (m[2] ? m[2].length > 1 : KERNEL_FLAGS.includes(key));
      (ok ? keep : dropped).push(w);
    });
    return { keep, dropped };
  }
  function biosKernelArgs() {
    const c = biosCfg(), w = [];
    if (c.verboseBoot) w.push("loglevel=7");
    if (c.kernelExtra) w.push(...kernelWords(c.kernelExtra).keep);
    return w.filter(Boolean).join(" ") || undefined;
  }
  // UEFI Setup › Advanced › Compile Threshold (engine tune key jit).
  function biosJit() { return ({ eager: 3000, lazy: 30000 })[biosCfg().jitPreset] || 0; }

  // The Linux desktop's Web (bbweb) asks for a page in the device's own browser. In the MiniOS shell that is
  // the Browser app's window; in the boot-menu flow (full-screen #bb-root, z-index 9000) that window opened
  // UNDER the emulator - tapping Web did nothing (build 113 fix): there the page opens in a full-screen
  // overlay with one native WebKit view (browser bridge) and a Close button back to the guest.
  let hostBrowser = null, hostBrowserEvents = false;
  function openHostBrowser(u, guestName) {
    const q = u.trim();
    const url = !q ? "https://duckduckgo.com/" : /^https?:\/\//i.test(q) ? q
      : (/^[\w-]+(\.[\w-]+)+(\/\S*)?$/.test(q) && !q.includes(" ")) ? "https://" + q
      : "https://duckduckgo.com/?q=" + encodeURIComponent(q);
    const fb = document.getElementById("framebuffer"), bb = document.getElementById("bb-root");
    const shellVisible = fb && !fb.classList.contains("hidden") && (!bb || bb.style.display === "none");
    if (shellVisible || !(window.Bridge && Bridge.onDevice)) {
      try { Apps.launch("browser", { url: q || undefined, reuse: true, maximize: true }); } catch (e) {}
      return;
    }
    if (hostBrowser) { Bridge.call("browser", "navigate", { id: hostBrowser.id, url }); return; }
    const id = "hb" + Date.now(), ov = document.createElement("div");
    ov.style.cssText = "position:fixed;inset:0;z-index:9500;background:#fff;display:flex;flex-direction:column;" +
      "font:600 14px system-ui,sans-serif";
    ov.innerHTML = '<div style="display:flex;gap:8px;align-items:center;padding:8px 10px;background:#eef2f8;border-bottom:1px solid #d9dee7">' +
      '<button data-a="close" style="height:32px;padding:0 14px;border-radius:8px;border:0;background:#0067c0;color:#fff;font:inherit">✕ Back to ' + (guestName || "Linux") + '</button>' +
      '<button data-a="back" style="height:32px;width:36px;border-radius:8px;border:1px solid #d9dee7;background:#fff;font:inherit">‹</button>' +
      '<button data-a="forward" style="height:32px;width:36px;border-radius:8px;border:1px solid #d9dee7;background:#fff;font:inherit">›</button>' +
      '<button data-a="reload" style="height:32px;width:36px;border-radius:8px;border:1px solid #d9dee7;background:#fff;font:inherit">⟳</button>' +
      '<input data-t type="text" inputmode="url" autocapitalize="off" autocorrect="off" spellcheck="false" placeholder="Search or type an address" ' +
      'style="flex:1;min-width:0;height:32px;padding:0 10px;border-radius:8px;border:1px solid #d9dee7;background:#fff;color:#1b1f24;font:500 14px system-ui,sans-serif"></div>' +
      '<div data-v style="flex:1"></div>';
    document.body.appendChild(ov);
    const view = ov.querySelector("[data-v]"), title = ov.querySelector("[data-t]");
    // the address field (1.2): typed keys must not reach the guest's keyboard handlers
    const toUrl = (t) => { t = t.trim(); return !t ? "" : /^https?:\/\//i.test(t) ? t : (/^[\w-]+(\.[\w-]+)+(\/\S*)?$/.test(t) && !t.includes(" ")) ? "https://" + t : "https://duckduckgo.com/?q=" + encodeURIComponent(t); };
    title.value = url;
    ["keydown", "keyup", "keypress", "input", "pointerdown", "touchstart"].forEach((n) => title.addEventListener(n, (e) => {
      e.stopPropagation();
      if (n === "keydown" && e.key === "Enter") { const t = toUrl(title.value); if (t) { Bridge.call("browser", "navigate", { id, url: t }); title.blur(); } }
    }));
    title.addEventListener("focus", () => { try { title.select(); } catch (e) {} });
    const rect = () => { const r = view.getBoundingClientRect(); return { x: r.left, y: r.top, w: r.width, h: r.height }; };
    const fit = () => Bridge.call("browser", "setFrame", { id, rect: rect() });
    hostBrowser = { id, title };
    if (!hostBrowserEvents && Bridge.onEvent) {   // (the bridge has no off(): one listener for every overlay)
      hostBrowserEvents = true;
      Bridge.onEvent("browser:state", (s) => { if (hostBrowser && s && s.id === hostBrowser.id) { if (document.activeElement !== hostBrowser.title) hostBrowser.title.value = s.url || s.title || ""; } });
    }
    Bridge.call("browser", "open", { id, url, rect: rect() });
    window.addEventListener("resize", fit);
    ov.addEventListener("click", (e) => {
      const a = e.target && e.target.dataset && e.target.dataset.a;
      if (!a) return;
      if (a !== "close") { Bridge.call("browser", a, { id }); return; }
      Bridge.call("browser", "close", { id });
      window.removeEventListener("resize", fit);
      ov.remove(); hostBrowser = null;
    });
  }

  function nowMs() { return (window.performance && performance.now) ? performance.now() : (+new Date()); }

  function loadLib() {
    return new Promise((res, rej) => {
      if (window.V86 || window.V86Starter) return res();
      const s = document.createElement("script");
      s.src = LIB;
      s.onload = res;
      s.onerror = () => rej(new Error("v86 engine not found in the app"));   // engines only ever come with the app
      document.head.appendChild(s);
    });
  }

  // Render the full emulator UI into `body` — a WM window body OR a full-screen
  // Bootbox container. args: { guest, customUrl, customKind, ram, autoboot, onExit }.
  function renderEmulator(body, args) {
        args = args || {};
        // A custom medium chosen in the Bootbox BIOS (imported ISO / arbitrary URL).
        if (args.customUrl) { setCfg({ guest: "custom", img: args.customUrl, kind: args.customKind || "cdrom" }); args.guest = "custom"; }
        const c = cfg();
        const startGuest = args.guest || c.guest || "custom";
        const opts = GUESTS.map(g => `<option value="${g.id}" ${g.id === startGuest ? "selected" : ""}>${g.name}</option>`).join("");
        body.innerHTML = `<div class="emu-root">
          <style>
            .emu-root{display:flex;flex-direction:column;height:100%;background:#0b0b0d;
              font-family:"Segoe UI Variable","Segoe UI",system-ui,sans-serif}
            .emu-bar{display:flex;align-items:center;gap:8px;padding:8px max(10px,env(safe-area-inset-right)) 8px max(10px,env(safe-area-inset-left));flex-wrap:wrap;
              background:linear-gradient(180deg,#0f1828,#0a111d);border-bottom:1px solid #1a2840;
              font-family:-apple-system,BlinkMacSystemFont,"SF Pro Text","Segoe UI",system-ui,sans-serif}
            .emu-bar .e-btn{display:inline-flex;align-items:center;gap:6px;height:34px;padding:0 13px;white-space:nowrap;
              border-radius:9px;border:1px solid #253858;background:#101a2c;color:#e8eefa;font-size:13.5px;
              font-weight:600;font-family:inherit;cursor:pointer;transition:background .12s,transform .06s}
            .emu-bar .e-btn:hover{background:#15233a}
            .emu-bar .e-btn:active{transform:scale(.97)}
            .emu-bar .e-btn:disabled{opacity:.5}
            .emu-bar .e-btn.accent{background:linear-gradient(#2b86f0,#1b6fdb);border-color:#3d93f5;color:#fff;box-shadow:0 4px 12px rgba(29,116,224,.35)}
            .emu-bar .e-btn.accent:hover{background:linear-gradient(#3590f7,#1f78e8)}
            .emu-bar .e-sel,.emu-bar .e-in{height:34px;border-radius:9px;border:1px solid #253858;background:#0b1321;
              color:#e8eefa;font-size:13.5px;font-weight:600;font-family:inherit;padding:0 10px}
            .emu-bar .e-in::placeholder{color:#5f7193}
            .emu-bar .e-sel{appearance:none;-webkit-appearance:none;padding-right:28px;cursor:pointer;
              background-image:url("data:image/svg+xml;utf8,<svg xmlns='http://www.w3.org/2000/svg' width='12' height='12' viewBox='0 0 12 12'><path d='M2 4l4 4 4-4' stroke='%238b9cb9' stroke-width='1.5' fill='none'/></svg>");
              background-repeat:no-repeat;background-position:right 9px center}
            .emu-bar .e-sel option{background:#0b1321;color:#e8eefa}
            .emu-bar .sep{width:1px;height:22px;background:#1f2f4a;margin:0 2px}
            .emu-bar .grow{flex:1}
            .emu-pill{display:inline-flex;align-items:center;gap:7px;height:28px;padding:0 11px;border-radius:999px;
              background:rgba(63,209,139,.1);color:#3fd18b;font-size:12.5px;font-weight:600;border:1px solid rgba(63,209,139,.35)}
            .emu-pill .led{width:8px;height:8px;border-radius:50%;background:#3fd18b;box-shadow:0 0 0 3px rgba(63,209,139,.18)}
            .emu-perf{display:inline-flex;align-items:center;gap:6px;height:28px;padding:0 11px;border-radius:999px;
              font-size:12.5px;font-weight:600;border:1px solid #253858;background:#0b1321;color:#8b9cb9;cursor:default}
            .emu-perf.fast{background:rgba(63,209,139,.1);color:#3fd18b;border-color:rgba(63,209,139,.35)}
            .emu-perf.medium{background:rgba(255,195,90,.1);color:#ffc35a;border-color:rgba(255,195,90,.35)}
            .emu-perf.slow{background:rgba(255,123,114,.1);color:#ff9b93;border-color:rgba(255,123,114,.4)}
            .emu-keys{display:flex;gap:6px;align-items:center;padding:6px 8px;background:#0c0c10;border-top:1px solid #23232a;overflow-x:auto;-webkit-overflow-scrolling:touch}
            .emu-keys .kbtn{flex:0 0 auto;min-width:42px;height:34px;padding:0 12px;border-radius:7px;border:1px solid #2a2a33;background:#17171d;color:#d6d6de;font:600 14px/1 "Cascadia Mono",Consolas,monospace;cursor:pointer}
            .emu-keys .kbtn:active{background:#26262f}
            .emu-keys .kbtn.primary{background:#0067c0;border-color:#1f86e0;color:#fff}
            .emu-keys .kbtn.on{background:#b45309;border-color:#d97706;color:#fff}
            .emu-osk{display:none;flex-direction:column;gap:5px;padding:6px 6px 2px;background:#0c0c10;border-top:1px solid #23232a;
              user-select:none;-webkit-user-select:none;-webkit-touch-callout:none;touch-action:manipulation}
            .emu-osk.open{display:flex}
            .emu-osk .r{display:flex;gap:5px}
            .emu-osk button{flex:1 1 0;min-width:0;height:38px;padding:0;border-radius:6px;border:1px solid #2a2a33;background:#1c1c24;
              color:#e4e4ec;font:600 13px/1 system-ui,sans-serif;white-space:nowrap;overflow:hidden}
            .emu-osk button:active{background:#33333d}
            .emu-osk button.m{background:#15151b;color:#aab}
            .emu-osk button.m.on{background:#b45309;border-color:#d97706;color:#fff}
            @media (max-width:560px){.emu-osk{gap:4px;padding:4px 3px 1px}.emu-osk .r{gap:3px}.emu-osk button{height:40px;font-size:15px;border-radius:5px}
              .emu-osk button.t{font-size:10.5px;letter-spacing:-.3px}}
            .emu-status{height:28px;display:flex;align-items:center;padding:0 max(12px,env(safe-area-inset-left));font-size:12px;color:#8b9cb9;
              background:#070c16;border-top:1px solid #1a2840;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;
              font-family:"Cascadia Mono",Consolas,monospace}
            /* iPhone (and any window whose short side is <= 500 px): the bar is ONE compact row - menu, Start,
               Stop, state, "⋯" - and "⋯" unfolds the rest; ⛶ in the key bar hides the bar altogether. */
            .emu-bar #more,.emu-bar .narrow{display:none}
            .phone .emu-bar{flex-wrap:nowrap;gap:6px;padding-top:5px;padding-bottom:5px}
            .phone .emu-bar .e-btn{height:30px;padding:0 10px;font-size:13px}
            .phone .emu-bar .e-sel,.phone .emu-bar .e-in{height:30px;font-size:13px}
            .phone .emu-bar #more{display:inline-flex}
            .phone .emu-bar .wide,.phone .emu-keys .wide{display:none}
            .phone .emu-bar .narrow{display:inline}
            .phone:not(.more) .emu-bar .x,.phone:not(.more) .emu-bar #perf{display:none !important}
            .phone.more .emu-bar{flex-wrap:wrap}
            .phone.more .emu-bar #guest{min-width:0 !important;flex:1 1 150px}
            .phone.more .emu-bar #more{background:#1b6fdb;border-color:#3d93f5}
            .phone .emu-keys{padding:5px 6px;gap:5px}
            .phone .emu-keys .kbtn{height:32px;padding:0 10px;min-width:38px}
            /* upright: two full rows, nothing off the right edge (the ☰ button - the way back to the boot menu - and
               the arrows were): tools above, keys below; with the on-screen keyboard open its own keys do the lower row. */
            @media (max-width:500px){
              .phone .emu-keys{flex-wrap:wrap;overflow-x:visible}
              .phone .emu-keys .kbtn{flex:1 1 auto;min-width:0;height:40px;padding:0 6px}
              .phone .emu-keys .tool{order:-2}
              .phone .emu-keys .brk{order:-1;flex:0 0 100% !important;height:0}
              .phone .emu-keys.osk .kbtn:not(.tool),.phone .emu-keys.osk .brk{display:none}
              .phone .emu-bar .e-btn,.phone .emu-bar .e-sel,.phone .emu-bar .e-in{height:38px}
              .phone .emu-bar .sep{display:none}
            }
            .emu-root.full .emu-bar{display:none}
            .emu-keys .kbtn.on2{background:#0067c0;border-color:#1f86e0;color:#fff}
            @media (max-height:500px){.phone .emu-status{display:none}
              .phone .emu-osk button{height:27px}.phone .emu-osk{gap:2px;padding-top:3px}
              .phone .emu-osk .r:first-child{display:none}}   /* sideways: no F-key row (Esc is in the key bar) */
            /* Zoom (🔍): the guest picture grows past the pane; the ✥ pad drags it around. */
            .emu-pan{display:none;position:absolute;right:10px;bottom:10px;z-index:60;width:52px;height:52px;border-radius:50%;
              align-items:center;justify-content:center;background:rgba(16,26,44,.82);border:1px solid #3d93f5;color:#dfe8f5;
              font-size:24px;touch-action:none;user-select:none;-webkit-user-select:none;cursor:grab}
            .emu-pan.on{display:flex}
            #screen_container>div{white-space:pre;font:14px/1.05 "Cascadia Mono",Consolas,monospace;color:#19c37d;transform-origin:center center}
            /* Scale the v86 graphical display to FILL the iPad screen (keep aspect, no
               distortion). v86 sets the canvas to the guest's native pixel size inline,
               so override with !important; object-fit:contain letterboxes as needed.
               ONLY v86's own canvas (a direct child): the 64-bit guests' noVNC canvas lives
               deeper in this container, and stretching ITS box to the pane while the picture
               is letterboxed inside made noVNC map every tap against the wrong rectangle —
               X right, Y off by the letterbox bar (the "cursor not aligned" bug on the Linux
               desktop and Android). noVNC sizes and centres its own canvas. */
            #screen_container>canvas{image-rendering:auto !important;position:absolute !important;
              top:var(--bby,0px) !important;left:var(--bbx,0px) !important;width:calc(100% * var(--bbz,1)) !important;
              height:calc(100% * var(--bbz,1)) !important;object-fit:contain !important}
            /* Hide the iPad trackpad/host pointer over the v86 screen: v86's mouse is
               RELATIVE, so a host pointer (absolute) drifts out of sync with the
               guest cursor. With it hidden, the guest cursor is the only one and you
               drive it like a laptop trackpad. (Not over the 64-bit panel: noVNC is
               absolute, so there the iPad pointer IS the cursor.) */
            #screen_container>canvas, #screen_container>div:not(.q64-wrap){cursor:none !important}
          </style>
          <div class="emu-bar">
            <button class="e-btn" id="exit" title="Power off and return to the boot menu">‹ <span class="wide">Boot menu</span><span class="narrow">Menu</span></button><span class="sep x"></span>
            <button class="e-btn accent" id="boot"><svg width="13" height="13" viewBox="0 0 16 16" fill="currentColor"><path d="M4 2l10 6-10 6z"/></svg>Start</button>
            <button class="e-btn" id="stop"><svg width="12" height="12" viewBox="0 0 16 16" fill="currentColor"><rect x="3" y="3" width="10" height="10" rx="1.5"/></svg>Stop</button>
            <button class="e-btn x" id="save" title="Save progress — snapshot this guest so it resumes here on the next boot">💾 Save</button>
            <button class="e-btn x" id="share" title="Move files between the Bootbox folder and the VM's /mnt/share — live, no reboot">📂 Share</button><span class="sep x"></span>
            <select class="e-sel x" id="guest" style="min-width:200px">${opts}</select>
            <input class="e-in x" id="img" style="min-width:160px;display:none" placeholder="Image URL (.iso/.img)">
            <select class="e-sel x" id="kind" style="width:96px">
              <option value="cdrom">CD/ISO</option><option value="hda">HDD</option><option value="fda">Floppy</option>
            </select>
            <input class="e-in x" id="ram" style="width:80px" type="number" value="1536" title="RAM (MB) for the 64-bit guests — up to 1536 (the engine's 3 GB WebAssembly heap must also hold the OS image; QEMU itself caps at 2047). More RAM helps big pip installs and file work; it does NOT speed up the CPU.">
            <select class="e-sel x" id="cores" style="width:104px;display:none" title="CPU cores for 64-bit QEMU guests. Changing this reboots the guest to apply it. Each core is a full software-emulated CPU, so more cores run genuinely in parallel but also run hotter and draw more power. Android is capped at 4 cores for memory and stability.">
              <option value="1">1 core</option>
              <option value="2" selected>2 cores</option>
              <option value="4">4 cores</option>
              <option value="6">6 cores</option>
              <option value="8">8 cores</option>
            </select>
            <select class="e-sel x" id="interp" style="width:128px;display:none" title="How the Linux guests run code that is not compiled yet. Fast (default): a compact interpreter WebKit can fully optimize - steady speed. Classic: the older, larger one (in WebKit some runs slow down to a crawl). Applies on the next boot; if Fast ever crashes, Bootbox switches back by itself.">
              <option value="fast">Fast interp.</option>
              <option value="classic">Classic interp.</option>
            </select>
            <span class="grow"></span>
            <span class="emu-perf x" id="perf" title="Emulation speed of this device (WASM JIT benchmark). Tap: web benchmark on this device.">⏱ testing…</span>
            <span class="emu-pill"><span class="led"></span><span id="state">Idle</span></span>
            <button class="e-btn" id="more" title="More: save, share, system, memory, cores">⋯</button>
          </div>
          <div id="screen_container" style="flex:1;background:#000;overflow:hidden;position:relative;display:flex;align-items:center;justify-content:center">
            <div></div>
            <canvas style="display:none"></canvas>
            <input id="kbd-capture" autocapitalize="off" autocorrect="off" autocomplete="off" spellcheck="false" aria-hidden="true"
              style="position:absolute;left:0;bottom:0;width:1px;height:1px;opacity:0;border:0;padding:0;font-size:16px;color:transparent;background:transparent">
            <span class="emu-pan" id="emu-pan" title="Drag to move the zoomed screen">✥</span>
          </div>
          <div class="emu-osk" id="emu-osk"></div>
          <div class="emu-keys" id="emu-keys">
            <button class="kbtn tool primary" id="kosk" data-k="osk" title="Show / hide the on-screen PC keyboard">⌨ Keyboard</button>
            <button class="kbtn tool" data-k="kbd" title="Type with the iPad / iPhone system keyboard">Aa <span class="wide">System keyboard</span></button>
            <button class="kbtn" data-k="esc">Esc</button>
            <button class="kbtn" data-k="tab">Tab</button>
            <button class="kbtn" id="kctrl" data-k="ctrl">Ctrl</button>
            <button class="kbtn" data-k="ctrlc">^C</button>
            <button class="kbtn tool" id="kzoom" data-k="zoom" title="Zoom the guest screen: 1× → 1.5× → 2× → 3×">🔍</button>
            <button class="kbtn tool" id="kfull" data-k="full" title="Show / hide the top bar (boot menu, stop, save, share, cores)">☰ <span class="wide">Top bar</span></button>
            <button class="kbtn tool" id="kfiles" data-k="files" style="display:none" title="Move files between this system and the iPad">📂 <span class="wide">Files</span></button>
            <span class="brk" style="flex:1"></span>
            <button class="kbtn" data-k="left">←</button>
            <button class="kbtn" data-k="up">↑</button>
            <button class="kbtn" data-k="down">↓</button>
            <button class="kbtn" data-k="right">→</button>
          </div>
          <div class="emu-status" id="status">Ready.</div>
        </div>`;
        const status = body.querySelector("#status");
        // ---- Phone layout + zoom ----
        const root = body.querySelector(".emu-root");
        // The top bar starts hidden (it took room from the guest screen); "☰ Top bar" in the key bar shows it.
        root.classList.add("full");
        document.documentElement.classList.remove("bb-osk");   // the keyboard starts closed
        const fitPhone = () => {
          if (!root.isConnected) { window.removeEventListener("resize", fitPhone); return; }
          const p = Math.min(window.innerWidth, window.innerHeight) <= 500;
          root.classList.toggle("phone", p);
          document.documentElement.classList.toggle("bb-phone", p);
          if (!p) root.classList.remove("more");
          applyZoom();
        };
        const scEl = body.querySelector("#screen_container"), panPad = body.querySelector("#emu-pan");
        const ZOOMS = [1, 1.5, 2, 3];
        let zoom = 1, zx = 0, zy = 0;
        // The 64-bit guests' viewer sizes its picture to its own host element, so the zoom resizes that
        // element (taps keep mapping exactly); v86's canvas follows the CSS variables.
        const zoomTarget = () => { const cv = scEl.querySelector(".q64-gui canvas"); return cv && cv.parentElement && !cv.parentElement.classList.contains("q64-gui") ? cv.parentElement : null; };
        const zoomPane = () => { const t = zoomTarget(); return t ? t.parentElement : scEl; };
        // The viewer skips a rescale when its pane is back at the size it last "expected" (noVNC
        // _clientHasExpectedSize): keyboard open -> closed left the picture tiny, top bar hidden -> shown left
        // it too big and cut off. So every change of the screen area forces a fresh fit.
        let refitT = 0;
        const refit = () => { clearTimeout(refitT); refitT = setTimeout(() => {
          try { const r = window.__rfb; if (r && r._rfbConnectionState === "connected") { r.scaleViewport = false; r.scaleViewport = true; } } catch (e) {}
        }, 60); };
        try { new ResizeObserver(refit).observe(scEl); } catch (e) {}
        function applyZoom() {
          const pane = zoomPane(), W = pane.clientWidth, H = pane.clientHeight;
          zx = Math.min(0, Math.max(-(zoom - 1) * W, zx)); zy = Math.min(0, Math.max(-(zoom - 1) * H, zy));
          scEl.style.setProperty("--bbz", String(zoom)); scEl.style.setProperty("--bbx", zx + "px"); scEl.style.setProperty("--bby", zy + "px");
          const t = zoomTarget();
          if (t) {
            if (zoom === 1) { t.style.position = ""; t.style.left = ""; t.style.top = ""; t.style.width = "100%"; t.style.height = "100%"; }
            else { t.style.position = "absolute"; t.style.left = zx + "px"; t.style.top = zy + "px"; t.style.width = (zoom * 100) + "%"; t.style.height = (zoom * 100) + "%"; }
          }
          refit();
          panPad.style.display = zoom > 1 ? "flex" : "none";   // inline: the 64-bit panel hides this container's children
          const zb = body.querySelector("#kzoom");
          if (zb) { zb.textContent = zoom > 1 ? "🔍 " + zoom + "×" : "🔍"; zb.classList.toggle("on2", zoom > 1); }
        }
        function nextZoom() {
          const pane = zoomPane(), W = pane.clientWidth, H = pane.clientHeight, old = zoom;
          zoom = ZOOMS[(ZOOMS.indexOf(zoom) + 1) % ZOOMS.length];
          // keep the middle of the view where it is
          zx = W / 2 - (W / 2 - zx) / old * zoom; zy = H / 2 - (H / 2 - zy) / old * zoom;
          applyZoom();
        }
        (function () {
          let pid = null, lx = 0, ly = 0;
          const stop = (e) => { e.stopPropagation(); };
          ["touchstart", "touchmove", "touchend", "mousedown", "click"].forEach((n) => panPad.addEventListener(n, (e) => { stop(e); if (e.cancelable) e.preventDefault(); }, { passive: false }));
          panPad.addEventListener("pointerdown", (e) => { stop(e); pid = e.pointerId; lx = e.clientX; ly = e.clientY; try { panPad.setPointerCapture(pid); } catch (x) {} });
          panPad.addEventListener("pointermove", (e) => {
            stop(e); if (e.pointerId !== pid) return;
            zx += (e.clientX - lx) * 2.5; zy += (e.clientY - ly) * 2.5; lx = e.clientX; ly = e.clientY; applyZoom();
          });
          const end = (e) => { stop(e); if (e.pointerId === pid) pid = null; };
          panPad.addEventListener("pointerup", end); panPad.addEventListener("pointercancel", end);
        })();
        // a reconnect gives the 64-bit viewer a new host element: put the zoom back on it
        const zoomKeep = setInterval(() => { if (!root.isConnected) { clearInterval(zoomKeep); return; } if (zoom > 1) applyZoom(); }, 2000);
        window.addEventListener("resize", fitPhone);
        body.querySelector("#more").addEventListener("click", () => root.classList.toggle("more"));
        fitPhone();
        const stateEl = body.querySelector("#state");
        const setState = (s) => { if (stateEl) stateEl.textContent = s; };
        const guestSel = body.querySelector("#guest");
        const imgInput = body.querySelector("#img");
        const kindSel = body.querySelector("#kind");
        const ramInput = body.querySelector("#ram");
        const coresSel = body.querySelector("#cores");
        const interpSel = body.querySelector("#interp");
        const perfEl = body.querySelector("#perf");
        let emu = null;
        let qemuTerm = null;   // 64-bit QEMU xterm (set when q64 boots); the keyboard routes here, not to v86 `emu`
        let panel64Ref = null; // the QEMU_PANEL (set in boot64); the keyboard routes to the GUI's noVNC when its tab is active
        let share = null;      // 64-bit guests: the Shared folder kept in step with the guest (vendor/qemu/fileshare.js)
        const filesBtn = body.querySelector("#kfiles");
        let qemuFs = null;     // 64-bit guest /share file API (read/write/list Module.FS "/share") for Save/Share
        // window.__q64Live: a QEMU-Wasm engine has instantiated in THIS page realm. Emscripten/QEMU can't be
        // re-instantiated in the same realm (workers + wasm SharedMemory persist), so a second boot (e.g. after
        // changing CPU cores/RAM) must reload the page for a clean restart — otherwise run.js reuses the live
        // self.Module and the guest is "stuck" at the 1st boot's -smp. Realm-level (not closure-level) so that
        // closing and reopening the emulator window still sees the engine that is already running in the page.

        // Detect emulation speed of this device. WKWebView gets WASM JIT, but its
        // strength varies (sideloaded/real device = fast; constrained = slow). We
        // benchmark a hot loop and tune defaults: slow → stay 32-bit; fast → 64-bit ok.
        // One run at launch can land while the page is still busy loading (an M5 iPad Pro showed
        // "Medium"), so a result that isn't "fast" is re-measured a few times once the page has
        // settled and the best run counts. Real slowness (no JIT: seconds per run) isn't re-run.
        const perfLoop = () => {
          const t0 = performance.now();
          let x = 0; for (let i = 0; i < 4e7; i++) { x = ((x + i * 3) ^ (i >> 2)) >>> 0; }
          window.__perfSink = x;
          return performance.now() - t0;
        };
        const perfSet = (ms, runs) => {
          const tier = ms < 90 ? "fast" : ms < 380 ? "medium" : "slow";
          cachedPerf = { tier, ms: Math.round(ms), jit: ms < 380, runs };
          try { console.log("[perf] JS benchmark " + Math.round(ms) + " ms (" + tier + ", best of " + runs + "), " + (navigator.hardwareConcurrency || "?") + " cores"); } catch (e) {}
        };
        if (!cachedPerf) perfSet(perfLoop(), 1);
        // Tap the speed badge: the web benchmark (JS / DOM / canvas) natively in this device's own
        // WebView - the same page the Linux desktop's browser runs emulated, same scale (1000 = M4).
        perfEl.style.cursor = "pointer";
        perfEl.addEventListener("click", () => {
          if (document.getElementById("bb-webbench")) return;
          const ov = document.createElement("div");
          ov.id = "bb-webbench";
          ov.style.cssText = "position:fixed;inset:0;z-index:99999;background:rgba(5,8,14,.86);display:flex;align-items:center;justify-content:center;padding:18px";
          ov.innerHTML = '<div style="position:relative;width:min(820px,100%);height:min(720px,100%);border-radius:14px;overflow:hidden;box-shadow:0 20px 60px rgba(0,0,0,.5)">' +
            '<iframe src="webbench.html" style="width:100%;height:100%;border:0;background:#0b0f17"></iframe>' +
            '<button style="position:absolute;top:10px;right:10px;font:600 14px -apple-system,sans-serif;padding:7px 14px;border:0;border-radius:8px;background:#1d2a40;color:#fff">Close</button></div>';
          ov.querySelector("button").onclick = () => ov.remove();
          document.body.appendChild(ov);
        });
        function showPerf() {
          const p = cachedPerf;
          const icon = p.tier === "fast" ? "⚡" : p.tier === "slow" ? "🐢" : "⏱";
          const label = p.tier === "fast" ? "Fast" : p.tier === "medium" ? "Medium" : "Slow";
          perfEl.className = "emu-perf " + p.tier;
          perfEl.textContent = icon + " " + label;
          perfEl.title = "Emulation benchmark: " + p.ms + "ms. " +
            (p.tier === "slow" ? "Close other apps, let the device cool down or turn Low Power Mode off." :
             "x86 is translated to WebAssembly, which runs at full speed here.");
          // Low Power Mode / heat cap the CPU clock: an iPad Air M3 that should score ~50 ms here showed
          // "Medium" and ran CPU-Z ~2.5x below the same software on a Mac. Say why, on the badge itself.
          if (window.Bridge && Bridge.onDevice) {
            Bridge.call("system", "power").then((pw) => {
              if (!pw) return;
              try { console.log("[perf] lowPower=" + pw.lowPower + " thermal=" + pw.thermal + " js=" + p.ms + "ms"); } catch (e) {}
              const why = pw.lowPower ? "Low Power Mode on — about half speed" :
                          pw.thermal >= 2 ? "iPad is hot — CPU throttled" : "";
              if (!why) return;
              perfEl.className = "emu-perf slow";
              perfEl.textContent = (pw.lowPower ? "🔋 " : "🌡 ") + why;
              perfEl.title = why + ". The emulator runs every guest instruction on the CPU, so it slows down with it. Tap: web benchmark on this device. " +
                (pw.lowPower ? "Turn Low Power Mode off (Settings › Battery) for full speed." : "Let the iPad cool down (or plug it in and remove the case).") +
                " JS benchmark: " + p.ms + " ms.";
            }).catch(() => {});
          }
        }
        showPerf();
        // re-measure a launch-time result that isn't "fast" (2, 5 and 10 s later; best run wins)
        [2000, 5000, 10000].forEach((delay) => setTimeout(() => {
          const p = cachedPerf;
          if (!perfEl.isConnected || p.tier === "fast" || p.ms >= 760) return;
          const ms = perfLoop();
          if (ms < p.ms) { perfSet(ms, (p.runs || 1) + 1); showPerf(); }
          else p.runs = (p.runs || 1) + 1;
        }, delay));

        function syncGuest() {
          const g = GUESTS.find(x => x.id === guestSel.value) || GUESTS[0];
          const kernelBoot = g.boot === "kernel";
          kindSel.disabled = kernelBoot;
          if (g.id === "custom") {
            imgInput.style.display = ""; imgInput.value = c.img || "";
            kindSel.value = c.kind || "cdrom";   // reflect the BIOS-chosen medium (ISO → CD/ISO)
          } else {
            imgInput.style.display = "none";
            if (g.kind) kindSel.value = g.kind;
          }
          ramInput.value = Math.min(g.maxRam || 1536,
            Math.max(g.minRam || 64, c.ram || g.ram || 512));   // restore RAM within this guest's safe range
          // cores apply to the 64-bit guests - and to the user's own image: 1 core = the classic 32-bit engine,
          // 2 or more = a PC on the multi-core engine (bootPc)
          coresSel.style.display = (g.boot === "q64" || g.id === "custom") ? "" : "none";
          if (g.id === "custom") coresSel.value = String(+cfg().pcCores || 1);
          else if (coresSel.__own) coresSel.value = String(+cfg().cores64 || +g.cores || 2);
          coresSel.__own = g.id === "custom";
          interpSel.style.display = g.fastTci ? "" : "none";   // the hot-loop interpreter: Linux guests + Android
          const maxCores = g.maxCores || 8, minCores = g.minCores || 1;
          // A warm-snapshot guest (Android) resumes ONLY at the vCPU count it was captured with, so
          // min == max pins and locks the selector; leaving it restores the user's remembered count.
          const pinned = minCores === maxCores;
          if (!pinned && coresSel.disabled) coresSel.value = String(+c.cores64 || +g.cores || 2);
          coresSel.disabled = pinned;
          if (+coresSel.value > maxCores) coresSel.value = String(maxCores);
          if (+coresSel.value < minCores) coresSel.value = String(minCores);
        }
        guestSel.onchange = syncGuest; syncGuest();
        if (args.ram) ramInput.value = args.ram;   // RAM chosen in the Bootbox BIOS overrides for this boot
        // persist the RAM count whenever the user edits it (so it's remembered)
        ramInput.addEventListener("change", () => { const v = Math.max(64, +ramInput.value || 0); if (v) setCfg({ ram: v }); });
        // CPU cores (64-bit guests): remembered across boots; the UEFI-Setup value seeds this boot.
        const initialGuest = GUESTS.find(x => x.id === guestSel.value) || GUESTS[0];
        coresSel.value = String(+args.cores || (initialGuest.id === "custom" ? +c.pcCores || 1 : +c.cores64 || +initialGuest.cores || 2));
        if (!coresSel.value) coresSel.value = "2";   // guard: unknown value -> select falls back
        if (+coresSel.value > (initialGuest.maxCores || 8)) coresSel.value = String(initialGuest.maxCores || 8);
        if (+coresSel.value < (initialGuest.minCores || 1)) coresSel.value = String(initialGuest.minCores || 1);
        interpSel.value = cfg().interp2 === "classic" ? "classic" : "fast";
        interpSel.addEventListener("change", () => {
          setCfg({ interp2: interpSel.value });
          try { status.textContent = "Interpreter set to " + (interpSel.value === "fast" ? "Fast" : "Classic") + " — applies on the next boot (press ⏻ Start to reboot)."; } catch (e) {}
        });
        // While a 64-bit guest runs, a different choice here only applies on the next boot: say so in the
        // menu itself ("8 on reboot"), so a screenshot of the toolbar never shows a core count the running
        // guest doesn't have (window.__q64Smp = the -smp it booted with).
        function markCores() {
          const live = window.__q64Live && window.__q64Smp;
          for (const o of coresSel.options)
            o.textContent = o.value + (live && o.selected && +o.value !== +window.__q64Smp ? " on reboot" : " cores");
        }
        coresSel.addEventListener("change", () => {
          if (guestSel.value === "custom") {
            setCfg({ pcCores: +coresSel.value || 1 });
            markCores();
            try { status.textContent = +coresSel.value > 1
              ? coresSel.value + " cores: the image starts as a PC on the multi-core engine (systems that support several processors use them all). Applies on the next start."
              : "1 core: the image starts on the classic engine. Applies on the next start."; } catch (e) {}
            return;
          }
          setCfg({ cores64: +coresSel.value || 2 });
          markCores();
          try { status.textContent = "CPU cores set to " + coresSel.value + " — applies on the next boot (press ⏻ Start to reboot)." + (window.__q64Live && window.__q64Smp ? " The guest is running with " + window.__q64Smp + " now." : ""); } catch (e) {}
        });

        async function boot() {
          const g = GUESTS.find(x => x.id === guestSel.value) || GUESTS[0];
          qemuTerm = null; qemuFs = null;   // reset; boot64 re-sets them once the 64-bit terminal is ready
          // The user's own image with more than one core: a PC on the multi-core engine (same reload rule).
          let pc = null;
          if (g.id === "custom" && +coresSel.value > 1) {
            pc = await pcGuest();
            if (pc) setCfg({ img: imgInput.value.trim(), kind: pc.pc.kind, pcCores: +coresSel.value });
          }
          // 64-bit mode runs on a different engine (QEMU-Wasm), not v86.
          if (g.boot === "q64" || pc) {
            setCfg({ guest: g.id });
            // If a 64-bit engine already ran in this realm, we CANNOT cleanly re-instantiate it (emscripten
            // workers + wasm SharedMemory are one-shot). Reload the page for a fresh realm and auto-resume the
            // boot — this is what makes a new CPU-core / RAM selection actually take effect (the "stuck at 2
            // cores" bug: without this, run.js reused the live Module and the guest kept the first boot's -smp).
            if (window.__q64Live) {
              // Carry cores+RAM in the reboot payload (not just via the debounced config save) so the new
              // selection is applied even if the page reloads before VFS's 250 ms save flushes.
              const reboot = JSON.stringify({ guest: g.id, cores: +coresSel.value || undefined, ram: +ramInput.value || undefined, t: Date.now() });
              try { sessionStorage.setItem("bootbox.reboot", reboot); } catch (e) {}
              try { localStorage.setItem("bootbox.reboot", reboot); } catch (e) {}   // survives a fresh web view
              if (share) { status.textContent = "Saving files…"; try { await share.flush(9000); } catch (e) {} share.stop(); share = null; }
              try { status.textContent = "Rebooting to apply new settings…"; } catch (e) {}
              // Prefer a FRESH web view (new WebContent process): a plain reload keeps the old process,
              // which still held the previous guest's ~2 GB of wasm memory, so the next 64-bit guest
              // failed with "Out of memory". Without the native call (Mac harness, old app) just reload.
              try {
                if (window.Bridge && typeof Bridge.call === "function") { await Bridge.call("system", "freshReload", {}); return; }
              } catch (e) {}
              location.reload();
              return;
            }
            return boot64(pc || g);
          }
          const kernelBoot = g.boot === "kernel";
          const img = g.id === "custom" ? imgInput.value.trim() : g.url;
          let kind = kindSel.value;
          if (/\.iso(\?|$)/i.test(img)) kind = "cdrom";   // an ISO image always boots as a CD-ROM
          const ramMB = Math.max(64, +ramInput.value || g.ram || 512);   // emulator is CPU-bound; more RAM just pressures the host
          // A real distro ISO chosen in the Bootbox BIOS shows up as a custom image.
          const dispName = g.id === "custom" ? ((img.split("/").pop() || "custom image")) : g.name;
          if (!kernelBoot && !img) { status.textContent = "Choose a guest or enter an image URL."; return; }
          setCfg({ guest: g.id, img, kind, ram: ramMB });   // remember the RAM count too
          setState("Booting…");
          status.textContent = "Loading x86 engine…";
          try {
            await loadLib();
            // Instant boot: restore a pre-booted desktop snapshot when present. A hosted
            // guest may carry a `state` URL; an imported disk NAME.img auto-restores from a
            // paired NAME.img.state.gz dropped in beside it (Files app / drag) — that file
            // is a v86 save-state of the already-booted desktop, so the guest resumes in
            // ~1s with drivers + network already up, instead of a multi-minute cold boot +
            // first-run driver setup. A missing snapshot just cold-boots as before.
            let initialState = null;
            // Resume from a saved snapshot unless UEFI Setup → Boot → "Resume Saved State"
            // is off. Try the user's SAVED progress for this image first (written by Save as
            // <image>.state.gz — it shadows a shipped snapshot of the same name), then a
            // shipped `state` snapshot, else cold-boot.
            const resumeOn = cfg().resumeState !== false;
            const savedSrc = (resumeOn && img && (kind === "hda" || kind === "hdb")) ? (img + ".state.gz") : null;
            for (const src of [savedSrc, resumeOn ? g.state : null]) {
              if (!src) continue;
              status.textContent = "Restoring saved desktop…";
              try { initialState = await fetchGunzip(resolveVmres(src)); } catch (e) { initialState = null; }
              if (initialState) break;
            }
            status.textContent = initialState
              ? "Resuming " + dispName + " — restored from snapshot."
              : "Booting " + dispName + " (" + ramMB + " MB RAM) — real x86. ISO streams from disk; a full distro cold-boots slowly in the software CPU.";
            const Ctor = window.V86 || window.V86Starter;
            const o = {
              wasm_path: WASM,
              memory_size: ramMB * 1024 * 1024,
              vga_memory_size: (g.vga || 16) * 1024 * 1024,
              screen_container: body.querySelector("#screen_container"),
              bios: { url: BIOS },
              vga_bios: { url: VGABIOS },
              autostart: true,
              // In-memory 9p share (mount tag "host9p") for LIVE host<->guest file
              // transfer without rebooting. The guest auto-mounts it at /mnt/share; the
              // app pushes files with emu.create_file(path, bytes) and pulls them back
              // with emu.read_file(path). Empty {} = fresh in-memory fs each boot.
              filesystem: {},
            };
            // Internet for the guest: v86 emulates an NE2000 NIC and bridges its
            // Ethernet frames to a WebSocket relay (browsers can't open raw TCP). The
            // guest still needs a DHCP client on eth0. Configurable: emulator cfg
            // `netRelay` = "off" disables it, or set your own wss:// relay URL.
            const netRelay = cfg().netRelay;
            if (netRelay !== "off") {
              o.network_relay_url = (typeof netRelay === "string" && /^wss?:\/\//.test(netRelay))
                ? netRelay : "wss://relay.widgetry.org/";
            }
            if (initialState) o.initial_state = { buffer: initialState };
            // Windows 9x + v86's JIT: VMM patches each VxD call site (INT 20h + device/service dword
            // -> direct call) the first time it runs, and v86's JIT sometimes re-runs the stale INT 20h
            // after its operand was patched -> "Invalid VxD dynamic link call from VMM(06)+00001B6A to
            // device C001" (0xC0010EA4 is the patched-in address) and "Windows protection error".
            // Measured 2026-10: ~70% of Win98 boots failed, Chrome and WebKit alike; with the JIT off
            // the same image booted every time, and the desktop was up just as fast. The patching
            // happens while Windows boots, so boot on the interpreter and turn the JIT on once the
            // desktop has been up for a while (a restored snapshot is past that point already).
            const win9x = !kernelBoot && !initialState && (g.id === "win98" || /win\s*9[58x]|win98|w98|winme/i.test(String(img || "")));
            if (win9x) o.disable_jit = true;
            if (kernelBoot) {
              // Fast path: boot the kernel + initrd directly (no BIOS/disk).
              o.bzimage = { url: g.bzimage };
              if (g.initrd) o.initrd = { url: g.initrd };
              if (g.cmdline) o.cmdline = g.cmdline;
            } else {
              // Stream big ISOs in chunks via HTTP range. Use the same-origin
              // loopback URL when available so the Content-Range header is readable.
              const src = resolveVmres(img);
              o[kind] = (src.indexOf("vmres://") === 0 || src.indexOf("http") === 0) ? { url: src, async: true } : { url: src };
              if (kind === "hda" || kind === "hdb") o.boot_order = 0x312;  // boot the installed system off the hard disk
            }
            emu = new Ctor(o);
            if (win9x) {
              const v86emu = emu, jitT0 = Date.now();
              let gfxSince = 0;
              const jitTimer = setInterval(() => {
                try {
                  if (emu !== v86emu) { clearInterval(jitTimer); return; }    // stopped / replaced
                  const cv = body.querySelector("#screen_container > canvas");
                  const gfx = cv && cv.width >= 640 && getComputedStyle(cv).display !== "none";
                  gfxSince = gfx ? (gfxSince || Date.now()) : 0;
                  if ((gfxSince && Date.now() - gfxSince > 15000) || Date.now() - jitT0 > 180000) {
                    const cpu = v86emu.v86 && v86emu.v86.cpu;
                    if (cpu && cpu.set_jit_config) {
                      cpu.set_jit_config(0, 0);
                      clearInterval(jitTimer);
                      console.log("[v86] Windows is up — JIT on (" + Math.round((Date.now() - jitT0) / 1000) + " s after start)");
                    }
                  }
                } catch (e) {}
              }, 2000);
            }
            // Scale the v86 TEXT-mode console to fill the screen too (CSS object-fit
            // only handles the graphical canvas). Re-fit on mode/size changes + resize.
            const fitText = () => {
              const cont = body.querySelector("#screen_container");
              const txt = cont && cont.querySelector("div");
              const cv = cont && cont.querySelector("canvas");
              if (!cont || !txt) return;
              if (cv && getComputedStyle(cv).display !== "none") { txt.style.transform = ""; return; } // graphical: CSS handles it
              txt.style.transform = "none";
              const sw = txt.scrollWidth, sh = txt.scrollHeight;
              if (sw < 8 || sh < 8) return;
              const s = Math.min(cont.clientWidth / sw, cont.clientHeight / sh);
              if (s > 0 && isFinite(s)) txt.style.transform = "scale(" + s.toFixed(3) + ")";
            };
            renderEmulator._fitText = fitText;
            if (!window.__emuFitHook) { window.__emuFitHook = true; window.addEventListener("resize", () => { try { renderEmulator._fitText && renderEmulator._fitText(); } catch (e) {} }); }
            emu.add_listener && emu.add_listener("emulator-ready", () => {
              setState("Running");
              status.textContent = "Running — real x86 CPU. Type on a hardware keyboard · touch: tap = click, press & drag = drag (like a mouse), two-finger tap = right-click · ⌨ Type = on-screen keyboard.";
              // A restored snapshot brings the guest's already-bound NIC back, but the
              // relay WebSocket lives outside the save-state — nudge it to (re)connect now
              // so the guest's network is live immediately instead of waiting on the timer.
              if (initialState && o.network_relay_url) {
                let netTries = 0;
                (function nudgeNet() {
                  const na = emu.network_adapter;
                  if (na && typeof na.connect === "function" && !na.socket) { try { na.connect(); } catch (e) {} }
                  if (++netTries < 5 && emu.network_adapter && !emu.network_adapter.socket) setTimeout(nudgeNet, 1200);
                })();
              }
              // All pointer input (touch, trackpad, wheel) is driven by installV86TouchMouse: paced
              // PS/2 packets + a measured acceleration curve, so taps land on the touched pixel. (The
              // old "keep v86's adapter on or clicks die" was really the burst problem it describes.)
              try { installV86TouchMouse(emu, { container: body.querySelector("#screen_container"), keyboardInput: body.querySelector("#kbd-capture"), status, key: img || g.id }); } catch (e) {}
              // Trackpad / Magic Keyboard: pointer-lock doesn't work on iPad, so rather than
              // capturing the pointer, installV86TouchMouse intercepts the mouse events and
              // absolutely tracks the system pointer — the guest cursor follows it like touch.
              for (const d of [100, 600, 1500, 4000]) setTimeout(fitText, d);
            });
            emu.add_listener && emu.add_listener("screen-set-size-text", () => setTimeout(fitText, 0));
            emu.add_listener && emu.add_listener("screen-set-mode", () => setTimeout(fitText, 30));
            // Mirror the guest serial console into the status line (boot visibility).
            let serial = "";
            emu.add_listener && emu.add_listener("serial0-output-byte", (b) => {
              const ch = String.fromCharCode(b);
              serial += ch;
              if (serial.length > 400) serial = serial.slice(-400);
              if (status._hold && nowMs() < status._hold) return;   // don't clobber a held Save/Share message
              status.textContent = serial.replace(/\n/g, " ⏎ ").slice(-180);
            });
          } catch (e) {
            status.textContent = "Emulator error: " + e.message;
          }
        }
        // 64-bit mode (x86_64) via QEMU-Wasm. Heavier than v86 but runs modern
        // 64-bit software. The QEMU-Wasm pack is bundled under web/vendor/qemu.
        // The user's own CD or disk image as a PC on the multi-core engine (run.js pcMachine). Needs the image
        // in the app's storage (read on demand with Range requests) and the GPU bridge device, which carries
        // the screen and the input. Returns null, with the reason on the status line, when it cannot be used:
        // the caller then starts the classic engine.
        async function pcGuest() {
          const img = imgInput.value.trim();
          let kind = kindSel.value;
          if (/\.iso(\?|$)/i.test(img)) kind = "cdrom";
          const why = (t) => { try { status.textContent = t + " Starting on 1 core."; } catch (e) {} return null; };
          if (!img) return null;
          if (img.indexOf("vmres://") !== 0 || location.protocol !== "http:") return why("More than one core needs an image stored in Bootbox, not a web address.");
          if (cfg().gpu === "off") return why("More than one core needs GPU Acceleration on (UEFI Setup).");
          if (!self.crossOriginIsolated) return why("The multi-core engine is not available here.");
          const url = resolveVmres(img);
          let size = 0;
          try {
            const r = await fetch(url, { headers: { Range: "bytes=0-0" }, cache: "no-store" });
            size = +((r.headers.get("Content-Range") || "").split("/")[1] || 0);
            try { await r.arrayBuffer(); } catch (e) {}
          } catch (e) {}
          if (!size) return why("The image could not be read.");
          const name = decodeURIComponent(img.split("/").pop() || "PC");
          return { id: "custom", name, boot: "q64", pc: { url, size, kind }, base: "vendor/qemu-aload/", gui: true, gpu: true,
            directDisplay: true, ram: 1024, minRam: 256, maxRam: 1536, fastTci: true,
            tune: { max: 40000, lazywasm: 1, share: 1, gcmem: 300, regtier: 200000 } };
        }

        async function boot64(g) {
          setState("Booting…");
          status.textContent = "Loading 64-bit engine (QEMU-Wasm, x86_64)…";
          try {
            if (!self.crossOriginIsolated) {
              setState("Needs isolation");
              status.textContent = "64-bit (x86_64) needs cross-origin isolation for SharedArrayBuffer. " +
                "Enabling it in the host; meanwhile use the fast 32-bit desktop.";
              return;
            }
            if (!window.QEMU_WASM) {
              await new Promise((res, rej) => {
                const s = document.createElement("script");
                s.src = "vendor/qemu/run.js?v=16";
                s.onload = res; s.onerror = () => rej(new Error("missing QEMU-Wasm pack"));
                document.head.appendChild(s);
              });
            }
            if (!g.pc) { try { await loadScriptOnce("vendor/qemu/fileshare.js"); } catch (e) { console.log("[share] " + e); } }
            if (!window.QEMU_PANEL) {
              await new Promise((res, rej) => {
                const s = document.createElement("script");
                s.src = "vendor/qemu/panel.js?v=118";
                s.onload = res; s.onerror = () => rej(new Error("missing QEMU panel"));
                document.head.appendChild(s);
              });
            }
            if (cachedPerf && cachedPerf.tier === "slow") {
              status.textContent = "64-bit on a slow device is very sluggish — close other apps and turn Low Power Mode off. Loading anyway…";
            }
            // "Desktop" guest → full-screen graphical desktop (no console); plain 64-bit → [ terminal | GUI-only ].
            const panel64 = window.QEMU_PANEL.make(body.querySelector("#screen_container"), { mode: g.gui ? "desktop" : "console" });
            // Download the rootfs on first boot (hosted on GitHub; cached after). No-op if bundled/cached.
            // A download screen covers the guest pane while it runs (and says why if it fails).
            let left = false;
            const dlCard = makeDownloadCard(body.querySelector("#screen_container"), g, {
              onCancel: (name) => {
                left = true;
                if (name) { try { Bridge.call("binary", "cancelDownload", { name }); } catch (e) {} }
                const x = body.querySelector("#exit");
                if (x && x.onclick) x.onclick(); else { dlCard.close(); setState("Idle"); status.textContent = "Download cancelled."; }
              },
            });
            for (; !g.pc;) {
              try { await ensureRootfs(g, status, setState, { noUpdate: !!(args && args.noUpdate), ui: dlCard }); break; }
              catch (e) {
                const why = (e && e.message) || String(e);
                if (left || why === "cancelled" || !body.isConnected) { dlCard.close(); return; }
                setState("Download needed");
                status.textContent = "Couldn't download the " + (g.android ? "Android" : "64-bit Linux") + " image (needs internet on first boot): " + why;
                const t = downloadFailText(why);
                if (!(await dlCard.fail(t[0], t[1], why))) return;
                setState("Booting…");
              }
            }
            dlCard.close();
            if (left || !body.isConnected) return;
            // Fit the guest into what this device lets one web page use: the app measures it once per iOS
            // version (MemoryProbe; 0/unknown on a Mac or in a browser) and iOS kills the page outright
            // past it. Besides guest RAM the page needs ~1 GB (engine, WebKit's compiled code, buffers).
            let ramMB = Math.min(g.maxRam || 1536, Math.max(g.minRam || 64, +ramInput.value || g.ram || 1536));
            if (g.pc) ramMB = Math.max(ramMB, 1024);   // the classic engine's small default starves a system that uses several cores
            let memNote = "";
            try {
              // The app measures it once per iOS version, right after launch (~30 s). Don't compete
              // with that measurement for memory: wait for it to finish.
              if (window.Bridge && Bridge.onDevice) {
                for (let i = 0; i < 60; i++) {
                  const info = await Bridge.call("system", "info").catch(() => null);
                  if (!info || !info.memProbeRunning) break;
                  status.textContent = "Measuring how much memory this device gives the emulator (first launch only)… " + i + " s";
                  await new Promise((r) => setTimeout(r, 1000));
                }
              }
              const ml = (window.Bridge && Bridge.onDevice) ? await Bridge.call("system", "memLimit") : null;
              const lim = (ml && +ml.limitMB) || 0;
              if (lim) {
                console.log("[mem] a page may use ~" + lim + " MB here (" + (ml.how || "?") + ")");
                const fit = Math.floor((lim - 1000) / 128) * 128;
                if (g.android) {
                  if (lim < 1900) memNote = " Heads-up: Android needs about 1.9 GB, and this device lets a page use about " + lim + " MB — iOS may stop it.";
                } else if (fit < ramMB) {
                  ramMB = Math.max(512, fit);
                  memNote = " Guest RAM set to " + ramMB + " MB to fit this device (a page may use ~" + lim + " MB).";
                }
              }
            } catch (e) {}
            if (memNote) { try { console.log("[mem]" + memNote); status.textContent += memNote; } catch (e) {} }
            // Every 64-bit boot uses the fastest engine settings. (Earlier versions stepped down through slower
            // ones after a page crash. That hid the crash and did not cure it: a page that runs out of memory
            // is not helped by a slower interpreter.) A crash is reported on the stop screen and in the log.
            // Fast interpreter (fasttci): in macOS WebKit Classic is 3-4x slower in two of three CPU-Z runs,
            // because WebKit sometimes never optimizes it. Classic stays a manual choice (toolbar, UEFI Setup).
            // region/indreg: a hot block and up to 8 blocks it leads to compile into one function; lddeopt: see
            // run.js. Mac WebKit: CPU-Z 12.8 / 34 -> 15.6 / 36, Android CoreMark 2550 -> 3200-3300.
            // hammock (x86 only): a short forward jump does not end a block: sysbench 519 -> 682 events/s.
            const fastTci = !!g.fastTci && cfg().interp2 !== "classic";
            // x86 only: xmmcache keeps scalar float registers in locals inside a block (CPU-Z single +15-20%);
            // gflush/tlbmin/deoptfast make a switch between programs about 2.5x cheaper; tlbgrow lets the address
            // lookup table double, up to 8192 entries, while a program that uses much memory runs (7-Zip +12%).
            const fullSpeed = Object.assign({ region: 8, indreg: 4, lddeopt: 1, hammock: 1 }, fastTci ? { fasttci: 1 } : {},
              g.android ? {} : { xmmcache: 31, gflush: 4, tlbmin: 10, deoptfast: 1, tlbgrow: 13, aot: 2 });
            if (cfg().q64safe6) setCfg({ q64safe6: undefined });   // a device an earlier version had slowed down
            // The app keeps this for the stop screen: which guest ran, how far it got and for how long.
            const guestState = (phase) => {
              try { if (window.Bridge && Bridge.onDevice) Bridge.call("system", "guestState", { name: g.name, phase }).catch(() => {}); } catch (e) {}
            };
            guestState("starting");
            let androidSet = false;
            let guestPhase = "";   // the start-up card's current step
            console.log("[engine] full speed: " + JSON.stringify(fullSpeed));
            // Wasm tail calls (the engine's TB-to-TB chaining) crash the page on the iPad (iPadOS 27.2
            // WebKit, arm64e) the moment the guest starts running (iPad Air M3). On iOS the engine chains with ordinary nested calls instead.
            // jit=10000 (build 98): WebKit makes every freshly compiled block pay a costly module compile
            // and start in its own wasm interpreter, so compiling after QEMU's default 1500 runs made
            // first-run code (opening an app, a menu, booting) far slower than in Chrome. Measured in a
            // WKWebView on the Mac (same engine): first terminal 17-23 s -> 5.5 s, panel at boot 78-89 s
            // -> 64-71 s, python3 start 7.1 -> 3.1 s; hot loops unchanged. (jit=300 was catastrophic.)
            const iosBase = (window.Bridge && Bridge.onDevice) ? { chain: 2, jit: 10000 } : {};
            const userJit = biosJit();   // UEFI Setup's compile threshold
            const tune = Object.assign({}, g.tune || {}, iosBase, userJit ? { jit: userJit } : {}, fullSpeed);
            if (g.gui) { try { panel64.showGui(); } catch (e) {} }   // the start-up card shows on the (still empty) screen
            // An image that carries a started desktop (linux-desktop v30, /pack/vm.state) continues from it instead of
            // booting: the desktop is there in seconds. The saved machine has its own memory size, core count and
            // processor features, so it is used only when the settings ask for that machine; anything else boots
            // normally. Fewer cores than it was saved with are fine: the guest switches the others off.
            const savedVm = g._pack ? g._pack.resume : g.pack && g.pack.resume;
            const wantCores = Math.max(g.minCores || 1, Math.min(g.maxCores || 8, +coresSel.value || (args && +args.cores) || 0));
            const resume = savedVm && wantCores && wantCores <= savedVm.cpus && ramMB === savedVm.ram && g.directDisplay && g.gpu && cfg().gpu !== "off" &&
              !biosKernelArgs() && ALL_CPU_FEATURES.every((f) => (biosCpuFlags() || "").split(",").includes("+" + f))
              ? { cpus: wantCores, size: directSize().join("x") } : undefined;
            if (savedVm) console.log("[state] " + (resume ? "continuing the saved desktop with " + resume.cpus + " cores" : "booting (settings differ from the saved desktop's)"));
            await window.QEMU_WASM.run({
              resume,
              screen_container: panel64.termHost,
              base: g.base || "vendor/qemu/",   // per-guest engine/rootfs dir (qemu-aload = the Python/Wine Alpine)
              // an updated guest image (ensureRootfs): its file in the imports store, file table and QEMU arguments
              pack: g._pack ? { url: location.origin + "/vmres/" + rawName(g._pack.name), files: g._pack.files, size: g._pack.rawSize, args: g._pack.args } : undefined,
              // the user's own image as a PC: the image is the pack, the firmware comes from the app (pack + preFiles)
              ...(g.pc ? window.QEMU_WASM.pcMachine({ url: g.pc.url, size: g.pc.size, kind: g.pc.kind, ram: ramMB,
                net: NET_BASE.replace(/^wss?:\/\//, "").replace(/\/.*$/, "") }) : {}),
              pcGuest: !!g.pc,
              engineBase: g.engineBase || undefined,   // terminal support files; Android may use a distinct engine module
              engineModuleBase: g.engineModuleBase || undefined,
              wasm: g.wasm || "qemu-system-x86_64.wasm",   // engine binary name (aarch64 guest = qemu-system-aarch64.wasm)
              netWs: NET_BASE + "/",   // in-app gVisor netstack (MiniOSApp.startNetStack) -> real internet
              vnc: NET_BASE + "/vnc",   // noVNC GUI bridge: netstack /vnc endpoint -> vn.Dial(guest x11vnc:5900)
              ram: ramMB,
              tbSizeMB: g.tbSizeMB, diskCacheMB: g.diskCacheMB,
              smp: resume ? ((window.__q64Smp = wantCores), savedVm.cpus) : (window.__q64Smp = wantCores || undefined),
              tune,   // engine JIT tunables (run.js writes /bootbox-tune; build-84+ engine reads it)
              compressedVnc: !!g.android,
              touchGuest: !!g.android,   // touches go straight to Android's touchscreen (run.js installDirectTouch)
              cpuModelId: g.cpuModelId,
              cpuFlags: !g.android && !g.pc ? biosCpuFlags() : undefined,
              kernelArgs: !g.android && !g.pc ? biosKernelArgs() : undefined,
              extraArgs: g.pc ? ["-device", "bbgpu"] : g.gpu && cfg().gpu !== "off"
                ? ["-device", "bbgpu"].concat(g.directDisplay ? ["-vga", "none", "-device", "virtio-gpu-pci,xres=" + directSize()[0] + ",yres=" + directSize()[1],
                    "-device", "virtio-tablet-pci", "-device", "virtio-keyboard-pci"] : [])
                : undefined,
              directDisplay: !!(g.directDisplay && g.gpu && cfg().gpu !== "off"),
              vncLabel: g.android ? "Android" : g.pc ? g.name : undefined,
              bootTitle: g.name,   // the start-up card on the screen of a full-screen guest (run.js bootInfo)
              bootCard: g.gui ? (t, info) => {
                const step = info && info.steps && info.steps[info.step - 1];
                if (step && step.label !== guestPhase) guestState(guestPhase = step.label);
                try { panel64.setGuiStatus(t, info); } catch (e) {}
              } : undefined,
              onScreen: () => {
                guestState("running");
                if (g.android && !androidSet) { androidSet = true; try { androidDeveloperOptions(); } catch (e) { console.log("[dev] " + e); } }
              },   // the guest's picture is on the screen
              appsKey: g.id === "x64pwd",   // desktop panel's Apps button -> openbox's menu key (run.js installAppsKey)
              // Desktop v14+: Linux's Web opens pages in the app's native Browser (the iPad's own WebKit,
              // ~300x the emulated one). run.js writes /share/.bootbox/native-web for the guest's launcher
              // and hands its console request (OSC 7777 "open;<url>") to onGuestOpenUrl.
              nativeWeb: false,   // 1.2 (3): Web in the Linux desktop is the guest's own browser again
              onGuestOpenUrl: (u) => openHostBrowser(String(u || "").trim()),
              onStatus: (m) => { try { status.textContent = m; } catch (e) {} },
              fileAgent: !g.android && !g.pc,   // Linux: save what is made in the home folder (fileshare.js)
              onReady: (r) => {
                setState("Running");
                if (!g.pc && window.BootboxShare && window.Bridge && Bridge.onDevice) {
                  try {
                    share = window.BootboxShare.start({ kind: g.android ? "android" : "linux", net: NET_BASE, phone: IS_PHONE,
                      onEvent: (t, ok) => { if (ok) { flashBtn(filesBtn, t.length > 34 ? "✓ Saved" : t, true); status._hold = nowMs() + 5000; status.textContent = t; } } });
                    filesBtn.style.display = "";
                  } catch (e) { console.log("[share] " + e); }
                }
                window.__q64Live = true;   // engine is live in this realm → a later reboot must reload (see boot()).
                qemuTerm = r && (r.xterm || r.term); qemuFs = r && r.fs; panel64Ref = panel64;
                try { panel64.setFs && panel64.setFs(qemuFs); } catch (e) {}   // Files tab ⬆/⬇ transfers
                try { panel64.setXterm(qemuTerm); } catch (e) {}
                try { if (r && r.connectGui) panel64.onGuiOpen = (host) => r.connectGui(host, panel64.setGuiStatus); } catch (e) {}
                if (g.gui) {   // full-screen desktop/Android guest
                  try { panel64.showGui(); } catch (e) {}   // the desktop IS the GUI → connect immediately
                  if (g.android) { try { installAndroidShell(panel64); } catch (e) { console.log("[shell] " + e); } }
                  status.textContent = g.pc
                    ? "Running — " + g.name + " as a PC with " + (window.__q64Smp || 2) + " cores. Changes to a disk image last until the guest stops."
                    : g.android
                    ? "Running — Android 12 (ARM64). Touch the screen directly; ⌨ Keyboard types text."
                    : "Running — Linux desktop. Tap Apps (bottom-left) or long-press the desktop for programs; ⌨ Keyboard types into the focused window.";
                } else {        // [ terminal | GUI ]: blank GUI until you launch an X program from the terminal
                  // LAZY DISPLAY (power/heat): do NOT connect noVNC on boot — a connected viewer renders
                  // the (blank) Xvnc framebuffer continuously = wasted CPU/GPU even with nothing on screen.
                  // Connect only when the user first taps the GUI pane (i.e. actually wants to see output).
                  try { panel64.setGuiStatus("Graphical output appears here. Launch an X app (e.g. `xeyes &`) or a Wine `.exe` in the terminal, then TAP here to show it."); } catch (e) {}
                  try {
                    const guiHost = panel64.guiHost;
                    if (guiHost) {
                      const connectOnce = () => { guiHost.removeEventListener("pointerdown", connectOnce, true); try { panel64.showGui(); } catch (e) {} };
                      guiHost.addEventListener("pointerdown", connectOnce, true);
                    }
                  } catch (e) {}
                  status.textContent = "Running — x86_64 Linux. Type in the terminal; start a graphical program, then tap the right pane to see it.";
                }
              },
              onError: (e) => { setState("64-bit error"); status.textContent = e.message; try { console.error("[q64] engine error:", (e && (e.stack || e.message)) || e); } catch (e2) {} },
            });
          } catch (e) {
            setState("64-bit pack needed");
            status.textContent = "64-bit mode error: " + e.message;
          }
        }

        body.querySelector("#boot").onclick = boot;
        body.querySelector("#stop").onclick = () => { try { emu && emu.stop && emu.stop(); setState("Stopped"); status.textContent = "Stopped."; } catch (e) {} };
        // Save progress: capture the live v86 state, gzip it (matching the restore path),
        // and POST it to the loopback server, which writes <image>.state.gz into the
        // snapshots store. The next boot of this image then auto-restores from it.
        // Visible top-bar feedback: briefly recolor + relabel a toolbar button so Save/Share confirm
        // RIGHT where the user tapped (the bottom status line is easy to miss / gets overwritten).
        const flashBtn = (btn, label, ok) => {
          if (!btn) return;
          const o = btn._orig || (btn._orig = btn.innerHTML);
          btn.textContent = label;
          btn.style.background = ok ? "#0a7d28" : "#b00020"; btn.style.color = "#fff"; btn.style.borderColor = "transparent";
          clearTimeout(btn._t); btn._t = setTimeout(() => { btn.innerHTML = o; btn.style.background = ""; btn.style.color = ""; btn.style.borderColor = ""; }, 4000);
        };
        const saveBtn = body.querySelector("#save");
        if (saveBtn) saveBtn.onclick = async () => {
          status._hold = nowMs() + 20000;   // keep our messages visible; the serial mirror won't overwrite them
          const g = GUESTS.find(x => x.id === guestSel.value) || GUESTS[0];
          if (g.boot === "q64") {   // 64-bit: save the files made in the guest now (they are saved by themselves too)
            if (!share) { status.textContent = "Start Linux or Android first."; flashBtn(saveBtn, "start it first", false); return; }
            saveBtn.disabled = true; status.textContent = "Saving files…";
            await share.flush(20000);
            saveBtn.disabled = false;
            status.textContent = "Your files are in the Files app: Bootbox › Shared."; flashBtn(saveBtn, "✓ Saved", true);
            return;
          }
          if (!emu || !emu.save_state || g.boot === "kernel") {
            status.textContent = "Save progress works for a booted disk/ISO guest."; flashBtn(saveBtn, "needs a disk guest", false); return;
          }
          const img = g.id === "custom" ? imgInput.value.trim() : g.url;
          const base = (img.split("/").pop() || "guest.img");
          saveBtn.disabled = true; setState("Saving…"); status.textContent = "Capturing state…";
          try {
            const state = await emu.save_state();
            let payload = state;
            if (typeof CompressionStream !== "undefined") {
              const cs = new CompressionStream("gzip");
              payload = await new Response(new Response(state).body.pipeThrough(cs)).arrayBuffer();
            }
            status.textContent = "Saving " + (payload.byteLength >> 20) + " MB…";
            const resp = await fetch("/save/" + encodeURIComponent(base + ".state.gz"), { method: "POST", body: payload });
            if (!resp.ok) throw new Error("HTTP " + resp.status);
            setState("Running"); status.textContent = "Saved — the next boot of " + base + " resumes right here."; flashBtn(saveBtn, "✓ Saved", true);
          } catch (e) {
            setState("Running"); status.textContent = "Save failed: " + (e.message || e); flashBtn(saveBtn, "✗ Save failed", false);
          } finally { saveBtn.disabled = false; }
        };
        // Live file transfer over the v86 9p share (the guest auto-mounts it at /mnt/share).
        // OUT: pull files the VM wrote there back into the Bootbox folder (visible in Files).
        // IN: push small files from the Bootbox folder into the VM. No reboot needed.
        const _pushedToVM = new Set();
        const shareBtn = body.querySelector("#share");
        if (shareBtn) shareBtn.onclick = async () => {
          status._hold = nowMs() + 15000;   // keep our messages visible; the serial mirror won't overwrite them
          if (share) { share.panel(body.querySelector("#screen_container")); return; }   // 64-bit
          if (!emu || !emu.create_file || !emu.fs9p || typeof emu.fs9p.read_dir !== "function") { status.textContent = "Start the VM first to share files."; flashBtn(shareBtn, "start VM first", false); return; }
          shareBtn.disabled = true; status.textContent = "Syncing files with the VM…";
          let inN = 0, outN = 0;
          try {                                  // OUT: VM /mnt/share -> Bootbox folder
            for (const n of (emu.fs9p.read_dir("/") || [])) {
              if (!n || n[0] === "." || _pushedToVM.has(n)) continue;   // skip dotfiles + ones we pushed in
              try {
                const bytes = await emu.read_file(n);
                if (!bytes) continue;
                if ((await fetch("/save/" + encodeURIComponent(n), { method: "POST", body: bytes })).ok) outN++;
              } catch (e) {}
            }
          } catch (e) {}
          try {                                  // IN: Bootbox folder -> VM /mnt/share
            const imports = (window.Bridge && await Bridge.call("binary", "list")) || [];
            for (const n of imports) {
              if (!n || _pushedToVM.has(n)) continue;
              if (/\.(img|iso|gz|bin|wasm|part)$/i.test(n) || /\.state\.gz$/i.test(n)) continue;  // skip VM disks/engine
              try {
                const resp = await fetch(resolveVmres("vmres://iso/" + n));
                if (!resp.ok) continue;
                const buf = new Uint8Array(await resp.arrayBuffer());
                if (buf.length > 64 * 1024 * 1024) continue;     // 64 MB cap
                await emu.create_file(n, buf);
                _pushedToVM.add(n); inN++;
              } catch (e) {}
            }
          } catch (e) {}
          shareBtn.disabled = false;
          status.textContent = "Shared " + inN + " file(s) into the VM (/mnt/share) · pulled " + outN + " out to the Bootbox folder."; flashBtn(shareBtn, "✓ " + inN + " in / " + outN + " out", true);
        };
        const exitBtn = body.querySelector("#exit");
        if (exitBtn) {
          if (args.onExit) exitBtn.onclick = async () => {
            if (exitBtn.disabled) return;
            if (share) {   // the guest's disk goes away with it: save what was made in it first
              exitBtn.disabled = true; exitBtn.textContent = "Saving files…";
              try { await share.flush(9000); } catch (e) {}
              share.stop(); share = null;
            }
            try { emu && emu.stop && emu.stop(); } catch (e) {} args.onExit();
          };
          else { const sp = exitBtn.nextElementSibling; if (sp && sp.classList.contains("sep")) sp.remove(); exitBtn.remove(); }   // windowed mode has the title-bar close button
        }

        // ---- Touch keyboard for v86 (iPad has no physical keys) ----
        // A hidden input summons the iOS soft keyboard on a tap; printable chars
        // go to keyboard_send_text, special/terminal keys to keyboard_send_scancodes
        // (XT set-1 codes). The key bar covers what iOS can't easily produce.
        (function setupKeyboard() {
          const kbd = body.querySelector("#kbd-capture");
          const screen = body.querySelector("#screen_container");
          const keysBar = body.querySelector("#emu-keys");
          const ctrlBtn = body.querySelector("#kctrl");
          if (!kbd || !screen) return;
          let ctrlOn = false;
          const setCtrl = (v) => { ctrlOn = v; if (ctrlBtn) ctrlBtn.classList.toggle("on", v); };
          const LETTER = { a:0x1E,b:0x30,c:0x2E,d:0x20,e:0x12,f:0x21,g:0x22,h:0x23,i:0x17,j:0x24,k:0x25,
            l:0x26,m:0x32,n:0x31,o:0x18,p:0x19,q:0x10,r:0x13,s:0x1F,t:0x14,u:0x16,v:0x2F,w:0x11,x:0x2D,y:0x15,z:0x2C };
          const SPECIAL = { Enter:[0x1C], Backspace:[0x0E], Tab:[0x0F], Escape:[0x01], Delete:[0xE0,0x53],
            ArrowUp:[0xE0,0x48], ArrowDown:[0xE0,0x50], ArrowLeft:[0xE0,0x4B], ArrowRight:[0xE0,0x4D] };
          const scan = (make) => {
            if (!emu || !emu.keyboard_send_scancodes) return;
            const brk = make.slice();
            for (let i = brk.length - 1; i >= 0; i--) { if (brk[i] !== 0xE0) { brk[i] |= 0x80; break; } }
            try { emu.keyboard_send_scancodes(make.concat(brk)); } catch (e) {}
          };
          const ctrlChar = (ch) => {
            const code = LETTER[(ch || "").toLowerCase()];
            if (emu && emu.keyboard_send_scancodes && code != null) { try { emu.keyboard_send_scancodes([0x1D, code, code | 0x80, 0x9D]); } catch (e) {} }
            else if (emu && emu.keyboard_send_text) { try { emu.keyboard_send_text(ch); } catch (e) {} }
          };
          const text = (s) => { if (emu && emu.keyboard_send_text) { try { emu.keyboard_send_text(s); } catch (e) {} } };
          const focusKbd = () => { try { kbd.focus({ preventScroll: true }); } catch (e) { try { kbd.focus(); } catch (e2) {} } };
          // --- 64-bit path: the QEMU guest reads a real terminal, so send ANSI bytes to the
          // xterm/pty (xterm.paste) instead of v86 PS/2 scancodes. qemuTerm is set in boot64. ---
          // Android Shell pane (1.1): while it is open, keys go to the adb shell instead of the screen.
          const shellOn = () => { try { return !!(window.__q64Shell && window.__q64Shell.open); } catch (e) { return false; } };
          const send64 = (s) => { try { if (shellOn()) { window.__q64Shell.paste(s); return; } qemuTerm && qemuTerm.paste(s); } catch (e) {} };
          // Cursor keys must respect the terminal's DECCKM (application-cursor-keys) mode: full-screen
          // TUIs (mc, ncdu, vi, htop) send ESC[?1h then expect ESC O A for ↑ (not ESC [ A). We paste
          // bytes directly (bypassing xterm's own mode-aware keymap), so we read the mode off xterm and
          // emit the right form — otherwise arrows do nothing inside those apps.
          const ARROW_L = { ArrowUp: "A", ArrowDown: "B", ArrowRight: "C", ArrowLeft: "D" };
          const appCursor = () => {
            try {
              const t = shellOn() ? window.__q64Shell.term : qemuTerm; if (!t) return false;
              if (t.modes && typeof t.modes.applicationCursorKeysMode === "boolean") return t.modes.applicationCursorKeysMode;
              const c = t._core || t.__core;
              const dm = c && ((c.coreService && c.coreService.decPrivateModes) || (c._coreService && c._coreService.decPrivateModes));
              return !!(dm && dm.applicationCursorKeys);
            } catch (e) { return false; }
          };
          const arrowSeq = (keyName) => { const L = ARROW_L[keyName]; return L ? ("\x1b" + (appCursor() ? "O" : "[") + L) : null; };
          const ANSI = { Enter: "\r", Backspace: "\x7f", Tab: "\t", Escape: "\x1b", Delete: "\x1b[3~",
            ArrowUp: "\x1b[A", ArrowDown: "\x1b[B", ArrowLeft: "\x1b[D", ArrowRight: "\x1b[C" };
          const ctrlByte = (ch) => String.fromCharCode(String(ch).toLowerCase().charCodeAt(0) & 0x1f);
          // --- GUI path: when the right pane shows the noVNC desktop (its tab is active and the RFB
          // is connected), route keys to the guest's X server via rfb.sendKey (keysym-based) instead
          // of the serial pty. For printable ASCII the X keysym == the char code; specials below. ---
          const GUIKS = { Enter: 0xff0d, Backspace: 0xff08, Tab: 0xff09, Escape: 0xff1b, Delete: 0xffff,
            ArrowUp: 0xff52, ArrowDown: 0xff54, ArrowLeft: 0xff51, ArrowRight: 0xff53 };
          const guiRfb = () => { const r = self.__rfb; return (r && r._rfbConnectionState === "connected") ? r : null; };
          const guiOn = () => { try { return !shellOn() && !!(panel64Ref && panel64Ref.isGuiActive && panel64Ref.isGuiActive() && guiRfb()); } catch (e) { return false; } };
          // Android's VNC bridge turns a keysym into the bare Linux key ('A' -> KEY_A, '!' -> KEY_1),
          // so capitals/symbols need a real Shift around them there (X servers add Shift themselves).
          const SHIFTED = "ABCDEFGHIJKLMNOPQRSTUVWXYZ~!@#$%^&*()_+{}|:\"<>?";
          const guiKey = (ks, ctrl) => {
            const r = guiRfb(); if (!r || !ks) return;
            const shift = !!(r._sock && r._sock.__bbTouch) && ks < 0x80 && SHIFTED.indexOf(String.fromCharCode(ks)) >= 0;
            try {
              if (ctrl) r.sendKey(0xffe3, "ControlLeft", true);     // hold Ctrl_L
              if (shift) r.sendKey(0xffe1, "ShiftLeft", true);
              r.sendKey(ks, null, true); r.sendKey(ks, null, false);
              if (shift) r.sendKey(0xffe1, "ShiftLeft", false);
              if (ctrl) r.sendKey(0xffe3, "ControlLeft", false);
            } catch (e) {}
          };
          const guiText = (s, ctrl) => { const str = String(s); for (let i = 0; i < str.length; i++) guiKey(str.charCodeAt(i), ctrl && i === str.length - 1); };
          // Hardware keyboards (iPad Magic Keyboard etc.) are captured NATIVELY in
          // HostView.swift and delivered via window.__emuKey (below): iPadOS routes
          // physical keys to the UIKit responder chain, NOT to the WKWebView page when
          // no web <input> is focused, so a web-only/focus-based path can't see them.
          // We therefore do NOT auto-focus the hidden input (focusing it would divert
          // hardware keys back to that unreliable web path). #kbd-capture is only for the
          // on-screen soft keyboard, summoned by "⌨ Type" or a touch tap.

          // Translate a key event into guest input; returns true if it consumed the key.
          const handleKey = (e) => {
            if (qemuTerm) {                                    // 64-bit
              // the shell pane's own xterm handles keys typed into it (soft keyboard / focused web input)
              if (shellOn() && e && e.target && window.__q64Shell.contains(e.target)) return false;
              if (guiOn()) {                                   // GUI tab active -> keys to the X desktop
                if (GUIKS[e.key]) { guiKey(GUIKS[e.key], ctrlOn || e.ctrlKey); if (ctrlOn) setCtrl(false); return true; }
                if (e.key && e.key.length === 1) { guiText(e.key, ctrlOn || e.ctrlKey); if (ctrlOn) setCtrl(false); return true; }
                return false;
              }
              if (ARROW_L[e.key]) { send64(arrowSeq(e.key)); return true; }  // DECCKM-aware cursor keys
              if (ANSI[e.key]) { send64(ANSI[e.key]); return true; }   // else feed the serial pty
              if (e.key && e.key.length === 1) {
                if (ctrlOn || e.ctrlKey) { send64(ctrlByte(e.key)); setCtrl(false); } else send64(e.key);
                return true;
              }
              return false;
            }
            if (!emu) return false;
            if (SPECIAL[e.key]) { scan(SPECIAL[e.key]); return true; }
            if (e.key && e.key.length === 1) {                 // printable char (hardware keyboard)
              if (ctrlOn || e.ctrlKey) { ctrlChar(e.key); setCtrl(false); } else text(e.key);
              return true;
            }
            return false;
          };
          kbd.addEventListener("keydown", (e) => { if (handleKey(e)) e.preventDefault(); });
          // Backstop: if a hardware key lands on the document instead of the (focused)
          // hidden input — e.g. focus was momentarily lost — still forward it. Bubble
          // phase so the input's own handler runs first (defaultPrevented => skip here,
          // no double-send). Self-removes once this emulator view is gone (no leak).
          const onDocKey = (e) => {
            if (!document.body.contains(kbd)) { window.removeEventListener("keydown", onDocKey); return; }
            if (e.target === kbd || e.defaultPrevented) return;
            if (handleKey(e)) e.preventDefault();
          };
          window.addEventListener("keydown", onDocKey);

          // Native hardware-keyboard bridge. HostView.swift (UIPress/UIKey) forwards
          // every physical key here, because WKWebView doesn't deliver hardware keys to
          // the page when no <input> is focused. info = {key,char,ctrl,alt,shift}.
          window.__emuKey = (info) => {
            try {
              if (!info) return;
              if (status) status.textContent = "⌨ " + (info.key || info.char || "?");   // on-screen proof a key arrived
              if (qemuTerm) {                                  // 64-bit
                const qk = info.key;
                if (guiOn()) {                                 // GUI tab active -> X desktop
                  if (GUIKS[qk]) { guiKey(GUIKS[qk], info.ctrl || ctrlOn); if (ctrlOn) setCtrl(false); return; }
                  const gch = info.char || (qk && qk.length === 1 ? qk : "");
                  if (gch) { guiText(gch, info.ctrl || ctrlOn); if (ctrlOn) setCtrl(false); }
                  return;
                }
                if (ARROW_L[qk]) { send64(arrowSeq(qk)); return; }   // DECCKM-aware cursor keys
                if (ANSI[qk]) { send64(ANSI[qk]); return; }    // else serial pty
                const qch = info.char || (qk && qk.length === 1 ? qk : "");
                if (!qch) return;
                if (info.ctrl || ctrlOn) { send64(ctrlByte(qch)); setCtrl(false); } else send64(qch);
                return;
              }
              if (!emu) return;
              const k = info.key;
              if (SPECIAL[k]) { scan(SPECIAL[k]); return; }
              const ch = info.char || (k && k.length === 1 ? k : "");
              if (!ch) return;
              if (info.ctrl || ctrlOn) { ctrlChar(ch); setCtrl(false); } else text(ch);
            } catch (e) {}
          };

          // ---- On-screen PC keyboard (1.1): a full layout with one-shot Shift / Ctrl / Alt / Win, routed to
          // whatever the guest reads: the noVNC desktop (X keysyms), the serial terminal (ANSI bytes) or
          // v86 (PS/2 set-1 scancodes; so Ctrl+Alt+Del reaches Windows). ----
          const osk = body.querySelector("#emu-osk"), oskBtn = body.querySelector("#kosk");
          let toggleOsk = null;
          if (osk) {
            const SH = { "`": "~", "1": "!", "2": "@", "3": "#", "4": "$", "5": "%", "6": "^", "7": "&", "8": "*", "9": "(", "0": ")",
              "-": "_", "=": "+", "[": "{", "]": "}", "\\": "|", ";": ":", "'": "\"", ",": "<", ".": ">", "/": "?" };
            const CHSC = { "`": 0x29, "1": 0x02, "2": 0x03, "3": 0x04, "4": 0x05, "5": 0x06, "6": 0x07, "7": 0x08, "8": 0x09, "9": 0x0A,
              "0": 0x0B, "-": 0x0C, "=": 0x0D, "[": 0x1A, "]": 0x1B, "\\": 0x2B, ";": 0x27, "'": 0x28, ",": 0x33, ".": 0x34, "/": 0x35, " ": 0x39 };
            const chKey = (c) => ({ ch: c, sh: SH[c] || c.toUpperCase(), sc: [LETTER[c] != null ? LETTER[c] : CHSC[c]] });
            const FKEY = (n) => ({ label: "F" + n, ks: 0xffbd + n, sc: [n <= 10 ? 0x3A + n : 0x56 + (n - 10)],
              ansi: ["", "\x1bOP", "\x1bOQ", "\x1bOR", "\x1bOS", "\x1b[15~", "\x1b[17~", "\x1b[18~", "\x1b[19~", "\x1b[20~", "\x1b[21~", "\x1b[23~", "\x1b[24~"][n] });
            const SPK = {
              Esc: { ks: 0xff1b, sc: [0x01], ansi: "\x1b" }, Bksp: { label: "⌫", w: 1.7, ks: 0xff08, sc: [0x0E], ansi: "\x7f" },
              Tab: { w: 1.5, ks: 0xff09, sc: [0x0F], ansi: "\t" }, Enter: { w: 1.9, ks: 0xff0d, sc: [0x1C], ansi: "\r" },
              Space: { label: " ", w: 4, ch: " ", sh: " ", sc: [0x39] }, Del: { ks: 0xffff, sc: [0xE0, 0x53], ansi: "\x1b[3~" },
              Ins: { ks: 0xff63, sc: [0xE0, 0x52], ansi: "\x1b[2~" }, Home: { w: 1.25, ks: 0xff50, sc: [0xE0, 0x47], ansi: "\x1b[H" },
              End: { w: 1.25, ks: 0xff57, sc: [0xE0, 0x4F], ansi: "\x1b[F" }, PgUp: { w: 1.25, ks: 0xff55, sc: [0xE0, 0x49], ansi: "\x1b[5~" },
              PgDn: { w: 1.25, ks: 0xff56, sc: [0xE0, 0x51], ansi: "\x1b[6~" },
              Up: { label: "↑", ks: 0xff52, sc: [0xE0, 0x48], arrow: "ArrowUp" }, Down: { label: "↓", ks: 0xff54, sc: [0xE0, 0x50], arrow: "ArrowDown" },
              Left: { label: "←", ks: 0xff51, sc: [0xE0, 0x4B], arrow: "ArrowLeft" }, Right: { label: "→", ks: 0xff53, sc: [0xE0, 0x4D], arrow: "ArrowRight" },
              Shift: { mod: "shift", w: 2.1 }, Ctrl: { mod: "ctrl", w: 1.3 }, Alt: { mod: "alt", w: 1.2 }, Win: { mod: "win", label: "❖", w: 1.2 },
            };
            for (let n = 1; n <= 12; n++) SPK["F" + n] = FKEY(n);
            const ROWS = [
              ["Esc", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12", "Del"],
              ["`", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "=", "Bksp"],
              ["Tab", "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "[", "]", "\\"],
              ["a", "s", "d", "f", "g", "h", "j", "k", "l", ";", "'", "Enter"],
              ["Shift", "z", "x", "c", "v", "b", "n", "m", ",", ".", "/", "Up", "PgUp"],
              ["Ctrl", "Win", "Alt", "Space", "Home", "End", "Left", "Down", "Right", "PgDn"],
            ];
            const mods = { shift: false, ctrl: false, alt: false, win: false };
            const defs = [];
            osk.innerHTML = ROWS.map((row) => '<div class="r">' + row.map((name) => {
              const d = SPK[name] || chKey(name); d.name = name; defs.push(d);
              return '<button data-o="' + (defs.length - 1) + '" class="' + (d.mod ? "m" : "") + (d.ch == null && (d.label || name).length > 1 ? " t" : "") + '" style="flex-grow:' + (d.w || 1) + '"></button>';
            }).join("") + "</div>").join("");
            const btns = Array.from(osk.querySelectorAll("button"));
            const paint = () => btns.forEach((b) => {
              const d = defs[+b.dataset.o];
              b.textContent = d.ch != null ? (mods.shift ? d.sh : d.ch) : (d.label != null ? d.label : d.name);
              if (d.mod) b.classList.toggle("on", mods[d.mod]);
            });
            const brk = (c) => { const b = c.slice(); for (let i = b.length - 1; i >= 0; i--) if (b[i] !== 0xE0) { b[i] |= 0x80; break; } return b; };
            const press = (d) => {
              if (d.mod) { mods[d.mod] = !mods[d.mod]; paint(); return; }
              const shift = mods.shift, ctrl = mods.ctrl || ctrlOn, alt = mods.alt, win = mods.win;
              const ch = d.ch != null ? (shift ? d.sh : d.ch) : null;
              try {
                if (qemuTerm && guiOn()) {                     // 64-bit desktop / Android: X keysyms
                  const r = guiRfb(), ks = ch != null ? ch.charCodeAt(0) : d.ks;
                  const M = [[ctrl, 0xffe3, "ControlLeft"], [alt, 0xffe9, "AltLeft"], [win, 0xffeb, "MetaLeft"], [shift, 0xffe1, "ShiftLeft"]].filter((m) => m[0]);
                  M.forEach((m) => r.sendKey(m[1], m[2], true));
                  r.sendKey(ks, null, true); r.sendKey(ks, null, false);
                  M.reverse().forEach((m) => r.sendKey(m[1], m[2], false));
                } else if (qemuTerm) {                         // 64-bit serial terminal: bytes
                  const out = d.arrow ? arrowSeq(d.arrow) : d.ansi ? d.ansi : ch != null ? (ctrl && ch !== " " ? ctrlByte(ch) : ch) : "";
                  if (out) send64((alt ? "\x1b" : "") + out);
                } else if (emu && emu.keyboard_send_scancodes) {   // v86: PS/2 scancodes
                  const M = [[ctrl, [0x1D]], [alt, [0x38]], [win, [0xE0, 0x5B]], [shift, [0x2A]]].filter((m) => m[0]).map((m) => m[1]);
                  let seq = [];
                  M.forEach((c) => { seq = seq.concat(c); });
                  seq = seq.concat(d.sc, brk(d.sc));
                  M.reverse().forEach((c) => { seq = seq.concat(brk(c)); });
                  emu.keyboard_send_scancodes(seq);
                }
              } catch (e) {}
              if (mods.shift || mods.ctrl || mods.alt || mods.win) { mods.shift = mods.ctrl = mods.alt = mods.win = false; paint(); }
              if (ctrlOn) setCtrl(false);
            };
            // click (like the key bar): WebKit on iOS reliably turns a tap into a click on the tapped button, while
            // pointerdown from quick taps was dropped or landed on a neighbouring key. Buttons don't take focus on
            // iOS, so this never summons or dismisses the soft keyboard.
            osk.addEventListener("click", (e) => {
              const b = e.target.closest("button[data-o]"); if (!b) return;
              e.preventDefault(); press(defs[+b.dataset.o]);
            });
            paint();
            toggleOsk = () => {
              const open = osk.classList.toggle("open");
              if (oskBtn) oskBtn.classList.toggle("on", open);
              if (keysBar) keysBar.classList.toggle("osk", open);
              document.documentElement.classList.toggle("bb-osk", open);   // (panel.js: the console keeps its room)
              try { status.textContent = open ? (root.classList.contains("phone") ? "Shift / Ctrl / Alt / ❖ apply to the next key" : "On-screen keyboard: on (Shift / Ctrl / Alt / ❖ apply to the next key)") : "On-screen keyboard: off"; } catch (e) {}
              try { window.dispatchEvent(new Event("resize")); } catch (e) {}   // the screen area shrank / grew
              refit();
            };
          }

          kbd.addEventListener("input", () => {                // soft keyboard (keydown is 229)
            const v = kbd.value; kbd.value = "";
            if (!v) return;
            if (qemuTerm) {
              if (guiOn()) { guiText(v, ctrlOn); if (ctrlOn) setCtrl(false); return; }   // GUI tab active -> X desktop
              if (ctrlOn) { send64(ctrlByte(v[v.length - 1])); setCtrl(false); } else send64(v); return;
            }
            if (ctrlOn) { ctrlChar(v[v.length - 1]); setCtrl(false); } else text(v);
          });
          if (keysBar) keysBar.addEventListener("click", (e) => {
            const b = e.target.closest("[data-k]"); if (!b) return;
            const k = b.dataset.k;
            if (k === "kbd") return focusKbd();
            if (k === "osk") { if (toggleOsk) toggleOsk(); return; }
            if (k === "zoom") { nextZoom(); return; }
            if (k === "files") { if (share) share.panel(body.querySelector("#screen_container")); return; }
            if (k === "full") { root.classList.toggle("full"); b.classList.toggle("on2", !root.classList.contains("full")); refit(); return; }
            if (k === "ctrl") return setCtrl(!ctrlOn);
            if (qemuTerm) {                                    // 64-bit
              if (guiOn()) {                                   // GUI tab active -> X desktop
                if (k === "ctrlc") { guiKey(0x63, true); }     // Ctrl+C
                else { const GK = { esc: GUIKS.Escape, tab: GUIKS.Tab, up: GUIKS.ArrowUp, down: GUIKS.ArrowDown, left: GUIKS.ArrowLeft, right: GUIKS.ArrowRight }; if (GK[k]) guiKey(GK[k]); }
                return;
              }
              const BTN2ARROW = { up: "ArrowUp", down: "ArrowDown", left: "ArrowLeft", right: "ArrowRight" };
              if (BTN2ARROW[k]) { send64(arrowSeq(BTN2ARROW[k])); return; }   // DECCKM-aware cursor keys
              const SEQ = { ctrlc: "\x03", esc: "\x1b", tab: "\t" };
              if (SEQ[k]) send64(SEQ[k]);   // else ANSI to the serial pty
              return;
            }

            if (k === "ctrlc") { if (emu && emu.keyboard_send_scancodes) { try { emu.keyboard_send_scancodes([0x1D, 0x2E, 0xAE, 0x9D]); } catch (e) {} } return; }
            const map = { esc:[0x01], tab:[0x0F], up:[0xE0,0x48], down:[0xE0,0x50], left:[0xE0,0x4B], right:[0xE0,0x4D] };
            if (map[k]) scan(map[k]);
          });
        })();

        if (args && args.autoboot) boot();
  }

  // Windowed launch (desktop app). The Bootbox flow uses renderFull() instead.
  function launch(args) {
    args = args || {};
    const win = WM.open({
      appId: "emulator", title: "x86 Emulator", icon: "🖥️", width: 820, height: 600,
      render(body) { renderEmulator(body, args); },
    });
    if (args && args.maximize && win) { try { WM.toggleMax(win.id); } catch (e) {} }
    return win;
  }

  // Full-screen render (Bootbox flow): fills `container`, no window chrome.
  function renderFull(container, args) {
    container.style.background = "#000";
    renderEmulator(container, args || {});
  }

  Apps.register({ id: "emulator", name: "x86 Emulator", icon: "🖥️", desktop: true, launch });
  window.Emulator = { renderFull, launch };
})();
