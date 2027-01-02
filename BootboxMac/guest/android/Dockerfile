# Android on the Mac: kernel, start-up files and the system image. The system is the complete, unchanged redroid build of
# Android 12 (AOSP) plus a browser and a calculator, which AOSP does not have.
# docker buildx build --platform linux/arm64 -f android/Dockerfile --build-context arm=../../ubuntu-build/android-arm \
#   --build-context line=../gpu --build-context termpage=../terminal --build-context xterm=../../Bootbox/web/vendor/qemu-aload \
#   --build-context mesa=OUT_OF_android/mesa.Dockerfile --output OUT .
FROM debian:bookworm AS kernel
RUN apt-get update >/dev/null && apt-get install -y gcc make flex bison bc libssl-dev libelf-dev git ca-certificates >/dev/null
WORKDIR /w
RUN git clone -q -b v6.1 --depth 1 https://github.com/torvalds/linux
WORKDIR /w/linux
COPY --from=arm kernel/new.config .config
RUN ./scripts/config -e DRM_VIRTIO_GPU -e DRM_VIRTIO_GPU_KMS -e DRM_VGEM -d DRM_VKMS -e VSOCKETS -e VIRTIO_VSOCKETS -e VIRTIO_FS -e USB_XHCI_HCD -e USB_XHCI_PCI -e USB_XHCI_PCI_RENESAS \
  -e INPUT_EVDEV -e SND_VIRTIO -e ARM64_LSE_ATOMICS -e SQUASHFS_ZSTD -d DRM_NOUVEAU -d DRM_MSM -d DRM_TEGRA -d WLAN -d MEDIA_SUPPORT -d DEBUG_INFO \
  && make ARCH=arm64 olddefconfig && grep -E "^CONFIG_(DRM_VIRTIO_GPU|VIRTIO_FS|USB_XHCI_PCI|HID_GENERIC|USB_HID|INPUT_EVDEV|INPUT_UINPUT|SQUASHFS_ZSTD|OVERLAY_FS|EXT4_FS)=" .config
RUN for o in USB_XHCI_PCI DRM_VGEM VIRTIO_VSOCKETS; do grep -q "^CONFIG_$o=y" .config || { echo "$o is missing"; exit 1; }; done
RUN make ARCH=arm64 -j8 Image >/dev/null && cp arch/arm64/boot/Image /Image

FROM debian:bookworm-slim AS tools
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl unzip zip default-jdk-headless android-sdk-build-tools apksigner zipalign
RUN curl -fL --retry 3 -o /p.zip https://dl.google.com/android/repository/platform-31_r01.zip && unzip -q -j /p.zip '*/android.jar' -d /sdk && \
  curl -fL --retry 3 -o /sdk/r8.jar https://dl.google.com/android/maven2/com/android/tools/r8/8.5.35/r8-8.5.35.jar

# The Terminal app: its page is the Mac app's (terminal/terminal.html with xterm.js)
FROM tools AS terminal
COPY android/terminal /src/Terminal
COPY --from=termpage terminal.html /src/Terminal/assets/
COPY --from=xterm xterm.js xterm.css /src/Terminal/assets/
RUN set -e; cd /src/Terminal; mkdir -p /b/c /b/d /out; aapt2 compile --dir res -o /b/res.zip; \
  aapt2 link -o /b/a.apk -I /sdk/android.jar -A assets --manifest AndroidManifest.xml /b/res.zip; \
  javac -nowarn --release 8 -encoding UTF-8 -cp /sdk/android.jar -d /b/c $(find src -name '*.java'); \
  java -cp /sdk/r8.jar com.android.tools.r8.D8 --release --min-api 26 --lib /sdk/android.jar --output /b/d $(find /b/c -name '*.class'); \
  (cd /b/d && zip -q -j ../a.apk classes.dex); zipalign -f 4 /b/a.apk /b/z.apk; \
  keytool -genkeypair -keystore /k.jks -storepass bootbox -keypass bootbox -alias k -keyalg RSA -keysize 2048 -validity 20000 -dname "CN=Bootbox" 2>/dev/null; \
  apksigner sign --ks /k.jks --ks-pass pass:bootbox --key-pass pass:bootbox --out /out/Terminal.apk /b/z.apk

FROM alpine:3.23 AS init
RUN apk add --no-cache gcc musl-dev linux-headers libdrm-dev busybox-static cpio e2fsprogs e2fsprogs-extra
COPY --from=line line.h /src/
COPY android/screen.c android/su.c android/init android/install.sh android/gpu.sh android/app.sh /src/
COPY --from=terminal /out/Terminal.apk /src/
RUN gcc -O3 -Wall -Wextra -static -I/usr/include/libdrm -I/src -o /screen /src/screen.c && gcc -Os -Wall -Wextra -static -o /su /src/su.c && strip /su && mkdir -p /r/bin /r/lib /r/usr/lib /r/etc /r/proc /r/sys /r/dev && \
  cp /bin/busybox.static /r/bin/busybox && cp /src/init /src/install.sh /src/gpu.sh /src/app.sh /src/Terminal.apk /screen /su /r/ && chmod +x /r/init && cp /etc/mke2fs.conf /r/etc/ && \
  for p in mke2fs e2fsck resize2fs; do f=$(command -v $p); cp -L $f /r/bin/$p; ldd $f | sed -n 's/.*=> \([^ ]*\).*/\1/p; s/^[[:space:]]*\(\/lib\/ld[^ ]*\).*/\1/p'; done | sort -u | \
  while read l; do mkdir -p /r$(dirname $l); cp -L $l /r$l; done && cd /r && find . | cpio -o -H newc | gzip -9 > /initrd

FROM tools AS apps
COPY --from=arm web /src/Web
COPY android/calculator /src/Calculator
# (the browser may hand a downloaded app package to the installer)
RUN sed -i 's|<uses-permission android:name="android.permission.INTERNET" />|&<uses-permission android:name="android.permission.REQUEST_INSTALL_PACKAGES" />|' /src/Web/AndroidManifest.xml && grep -q REQUEST_INSTALL /src/Web/AndroidManifest.xml
RUN keytool -genkeypair -keystore /k.jks -storepass bootbox -keypass bootbox -alias k -keyalg RSA -keysize 2048 -validity 20000 -dname "CN=Bootbox" 2>/dev/null; \
  set -e; for a in Web Calculator; do cd /src/$a; mkdir -p /b/$a/c /b/$a/d /out/$a; aapt2 compile --dir res -o /b/$a/res.zip; \
  aapt2 link -o /b/$a/a.apk -I /sdk/android.jar --manifest AndroidManifest.xml /b/$a/res.zip; \
  javac -nowarn --release 8 -encoding UTF-8 -cp /sdk/android.jar -d /b/$a/c $(find src -name '*.java'); \
  java -cp /sdk/r8.jar com.android.tools.r8.D8 --release --min-api 26 --lib /sdk/android.jar --output /b/$a/d $(find /b/$a/c -name '*.class'); \
  (cd /b/$a/d && zip -q -j ../a.apk classes.dex); zipalign -f 4 /b/$a/a.apk /b/$a/z.apk; \
  apksigner sign --ks /k.jks --ks-pass pass:bootbox --key-pass pass:bootbox --out /out/$a/$a.apk /b/$a/z.apk; rm -f /out/$a/*.idsig; done
# Overlays: only resources, for the system (icon shape) and the launcher (home screen)
COPY android/overlay /src/overlay
RUN set -e; for a in Icons Home; do cd /src/overlay/$a; mkdir -p /b/$a /ov/$a; aapt2 compile --dir res -o /b/$a/res.zip; \
  aapt2 link -o /b/$a/a.apk -I /sdk/android.jar --manifest AndroidManifest.xml /b/$a/res.zip; \
  zipalign -f 4 /b/$a/a.apk /b/$a/z.apk; apksigner sign --ks /k.jks --ks-pass pass:bootbox --key-pass pass:bootbox --out /ov/$a/$a.apk /b/$a/z.apk; rm -f /ov/$a/*.idsig; done

FROM redroid/redroid:12.0.0_64only-latest@sha256:a6c464bbedcf1dcb67dbf91f329fbb19bee5b50631f0ca6bda6ed7c41b0e64e2 AS stock
# The sound module: AOSP's own source and headers of the same release, linked against the system's libraries.
FROM debian:bookworm-slim AS audio
RUN apt-get update && apt-get install -y --no-install-recommends clang lld git ca-certificates
RUN for r in hardware/libhardware system/media system/core system/logging external/tinyalsa; do \
  git clone -q --depth 1 -b android-12.0.0_r32 https://android.googlesource.com/platform/$r /a/$r; done
COPY --from=stock /system /s
COPY android/audio.c /a/
RUN cd /a && L=$(find /s/apex/com.android.runtime /s/lib64 -name libc.so | head -1) && \
  clang --target=aarch64-linux-android31 -D__ANDROID__ -D__unused= -shared -fPIC -O2 -fno-stack-protector -U_FORTIFY_SOURCE -nostdlib \
  -isystem /usr/include/aarch64-linux-gnu -Ihardware/libhardware/modules/audio -Ihardware/libhardware/include -Isystem/media/audio/include \
  -Isystem/core/libcutils/include -Isystem/core/libsystem/include -Isystem/logging/liblog/include -Iexternal/tinyalsa/include -Iandroid -D__INTRODUCED_IN\(x\)= \
  -o /audio.so audio.c "$L" /s/lib64/liblog.so /s/lib64/libtinyalsa.so -fuse-ld=lld -Wl,-soname,audio.primary.redroid.so -Wl,-z,max-page-size=4096 -Wl,-z,defs && \
  readelf -Ws /audio.so | grep -E " (HMI|stub_module)$"
FROM alpine:3.23 AS system
RUN apk add --no-cache squashfs-tools libcap-getcap
COPY --from=stock / /r
COPY --from=apps /out /r/system/product/app
COPY --from=apps /ov /r/system/product/overlay
COPY android/wallpaper.jpg /r/system/media/wallpaper.jpg
RUN chmod 644 /r/system/media/wallpaper.jpg; chmod 755 /r/system/product/overlay/Icons /r/system/product/overlay/Home; chmod 644 /r/system/product/overlay/Icons/* /r/system/product/overlay/Home/*; rm -r /r/system/product/app/Browser2 /r/system/product/app/QuickSearchBox; echo ro.hw_timeout_multiplier=8 >> /r/system/build.prop; echo ro.config.wallpaper=/system/media/wallpaper.jpg >> /r/system/build.prop
# Mesa with the GPU driver in place of the system's own (only used with a GPU, see init)
COPY --from=mesa / /r/vendor
COPY --from=audio /audio.so /r/vendor/lib64/hw/audio.primary.redroid.so
RUN sed -i 's/samplingRates="44100"/samplingRates="48000"/' /r/vendor/etc/primary_audio_policy_configuration.xml && grep -q 'samplingRates="48000"' /r/vendor/etc/primary_audio_policy_configuration.xml
RUN chmod -R a+rX /r/vendor/lib64; chmod 755 /r/system/product/app/Web /r/system/product/app/Calculator; chmod 644 /r/system/product/app/Web/* /r/system/product/app/Calculator/* /r/vendor/lib64/hw/audio.primary.redroid.so; \
  getcap -r /r/system/bin /r/vendor/bin | head; mksquashfs /r /rootfs.img -comp zstd -Xcompression-level 15 -b 262144 -noappend -quiet && ls -l /rootfs.img
FROM scratch
COPY --from=kernel /Image /Image
COPY --from=init /initrd /initrd
COPY --from=system /rootfs.img /rootfs.img
