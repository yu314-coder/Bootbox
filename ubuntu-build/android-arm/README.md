# Android 12 ARM64 guest (Android v10, Nov 2026)

Bootbox's Android is real arm64-v8a Android (redroid 12.0.0_64only, arm64), so apps that ship only ARM native
code install and run. It runs on the aarch64 build of the Bootbox engine (`engine/Dockerfile.engine`
target `engine-only-aarch64`, shipped as `Bootbox/web/vendor/qemu-aarch64/`).

No container runtime: `init` (busybox initramfs) does what Docker does for redroid - devtmpfs, Binder nodes
0666, clock from the host info share, DHCP, read-only SquashFS root under a tmpfs overlay, `/data` on the
userdata disk - then `switch_root`s into Android's own `/init` with the redroid boot properties.

- kernel: Linux 6.1, `make ARCH=arm64 defconfig` merged with `kernel-arm64.fragment` (the x86 Android
  guest's options: Binder, DRM+VGEM, dma-heap, uinput, PSI, ...), debug options off (`kernel-arm64.config`).
- image: `assemble.sh` (arm64 alpine container, `/in` = `docker export` of redroid arm64 as redroid.tar, the
  GPU overlay `ubuntu-build/android-gpu`, Mesa from `engine/bbgpu/mesa/android/Dockerfile --build-arg ABI=aarch64`,
  the display bridge from `Dockerfile.android-vnc-arm64`, `android-config/init.zygote64.rc`).
- native rig (qemub container, its QEMU built with `--target-list=x86_64-softmmu,aarch64-softmmu`):
  `aboot-arm.sh` (adb :6558), `asetup-arm.sh` + `arestart.sh` + `alayout.sh` (Lawnchair home, wallpaper,
  gesture nav -> userdata-lawn), `capture-arm.sh` (capnet + `acap-arm.sh` + `android-gpu/aprep.sh` + migrate),
  `mkpack-arm.py` (pack + load.js).
- Gotchas: a framework soft restart (`stop; start`) leaves user 0 in BOOTING (home = FallbackHome) - reboot the
  VM instead; zombie QEMU processes in the container fool `pgrep` loops.

## Image v15 (December 2026)

- **Keyboard.** The display / input bridge (`ubuntu-build/android-vnc/bootbox_android_vnc.c`) mapped letter
  keysyms onto Linux key codes as if the codes were alphabetical (`KEY_A + n`); they follow the keyboard
  rows, so only a few letters typed correctly. It uses a 26-entry table now.
- **Web browser** (`web/`): one Activity over the system WebView - toolbar, address / search bar, tabs,
  downloads, an advertising-host block list. `web/Dockerfile` builds it without Gradle (aapt2, javac, d8,
  apksigner); it is installed into `/data` before the capture, put on the home screen in place of the
  WebView test shell (which is disabled) and compiled + started once by `aprep.sh`.
- **Clock and default route** (`android-gpu/bootbox-clock.sh`, service `bootbox-clock`): read from the pack
  share on every start, so a resumed Android has today's date (HTTPS) and a route without help from the app.
  `capture-arm.sh` holds the service for 40 s around the save: a mounted 9p share blocks it.
- The native rig's QEMU is this repository's `engine/qemu-wasm` built for the host
  (`--target-list=aarch64-softmmu --with-coroutine=ucontext --enable-virtfs`) with `hw/misc/meson.build`
  listing `bbgpu_r.c`, `bbgpu_render.c`, `bbgpu_egl.c` (+ `-lEGL -lGLESv2`) instead of the WebGL files,
  `qemu/cacheinfo.h` included in `include/tcg/tcg.h`, and three zero definitions for the statistics
  counters that live in the wasm backend (`bb_stats`, `bb_st_tbgen`, `bb_st_halt`).
- A new image can start from the previous pack: its `rootfs.bin` (`unsquashfs`, change, `mksquashfs -comp lz4
  -Xhc -b 262144`) and its `userdata.qcow2` boot cold on the rig.
- `aprep.sh` restarts the launcher only after SystemUI is back. Restarted together, the launcher laid the
  home screen out without the system bars and kept it: the icon row sat 22 px high with its labels cut off.
  On a disk that was already prepared once, run it with `GLANCE_DONE=1` (the At-a-Glance taps toggle).
- Known: uninstalling an app restarts Android's system process (the disabled KeyChain package fails an
  assertion in the device-policy service).

