# Kernel and start-up files of Android on the Mac. The system itself (rootfs, userdata) is the iPad app's Android image.
# docker buildx build --platform linux/arm64 -f android/Dockerfile --build-context cfg=../../ubuntu-build/android-arm/kernel --output OUT .
FROM debian:bookworm AS kernel
RUN apt-get update >/dev/null && apt-get install -y gcc make flex bison bc libssl-dev libelf-dev git ca-certificates >/dev/null
WORKDIR /w
RUN git clone -q -b v6.1 --depth 1 https://github.com/torvalds/linux
WORKDIR /w/linux
COPY --from=cfg new.config .config
RUN ./scripts/config -e DRM_VIRTIO_GPU -e DRM_VIRTIO_GPU_KMS -d DRM_VGEM -d DRM_VKMS -e VIRTIO_FS -e USB_XHCI_HCD -e USB_XHCI_PCI \
  -e INPUT_EVDEV -e SND_VIRTIO -e ARM64_LSE_ATOMICS -d DRM_NOUVEAU -d DRM_MSM -d DRM_TEGRA -d WLAN -d MEDIA_SUPPORT -d DEBUG_INFO \
  && make ARCH=arm64 olddefconfig && grep -E "^CONFIG_(DRM_VIRTIO_GPU|VIRTIO_FS|USB_XHCI_PCI|HID_GENERIC|USB_HID|INPUT_EVDEV|INPUT_UINPUT|SQUASHFS_LZ4|OVERLAY_FS|EXT4_FS)=" .config
RUN make ARCH=arm64 -j8 Image >/dev/null && cp arch/arm64/boot/Image /Image
FROM alpine:3.23 AS init
RUN apk add --no-cache gcc musl-dev linux-headers libdrm-dev busybox-static cpio
COPY android/screen.c android/init /src/
RUN gcc -O3 -Wall -Wextra -static -I/usr/include/libdrm -o /screen /src/screen.c && mkdir -p /r/bin /r/proc /r/sys /r/dev && cp /bin/busybox.static /r/bin/busybox && \
  cp /src/init /r/init && chmod +x /r/init && cp /screen /r/screen && cd /r && find . | cpio -o -H newc | gzip -9 > /initrd
FROM scratch
COPY --from=kernel /Image /Image
COPY --from=init /initrd /initrd
