# System disk of the Mac app's Linux. ARCH=arm64 runs on the Mac's own processor; with ARCH=amd64 every program is an
# x86-64 one that Apple's Rosetta translates, on the same ARM64 kernel.
# The disk is small; the app makes its file larger and the system fills it at the next start (setup.sh).
# docker buildx build --build-arg ARCH=amd64 --build-context gpu=OUT_OF_gpu/Dockerfile --output OUT .
ARG ARCH=arm64
FROM --platform=linux/arm64 alpine:3.23 AS kernel
RUN apk add --no-cache linux-virt e2fsprogs
COPY rosetta-init.sh system.sh /
COPY --from=gpu / /gpu
RUN tar -C /gpu -czf /usr/share/bootbox.tar.gz . && cp /system.sh /usr/share/bootbox.sh && sh /rosetta-init.sh && mkinitfs -F "base ext4 virtio rosetta" -o /initrd $(ls /lib/modules)
FROM --platform=linux/$ARCH alpine:3.23 AS sys
COPY packages.sh /
RUN sh /packages.sh && rm /packages.sh
COPY setup.sh system.sh /
COPY --from=gpu / /
RUN sh /setup.sh && rm /setup.sh /system.sh
FROM --platform=linux/arm64 alpine:3.23 AS pack
RUN apk add --no-cache e2fsprogs python3
COPY --from=sys / /r
COPY --from=kernel /lib/modules /r/lib/modules
COPY --from=kernel /boot/vmlinuz-virt /initrd /k/
RUN echo bootbox > /r/etc/hostname; echo "127.0.0.1 localhost bootbox" > /r/etc/hosts; ln -sf /run/resolv.conf /r/etc/resolv.conf; mkdir -p /o /r/proc /r/sys /r/dev /r/run; cp /k/initrd /o/initrd; \
 python3 -c "import zlib;b=open('/k/vmlinuz-virt','rb').read();i=b.find(b'\x1f\x8b\x08');k=b if b[56:60]==b'ARMd' and b[:2]!=b'\x1f\x8b' and b[4:8]!=b'zimg' else zlib.decompressobj(31).decompress(b[i:]);assert k[56:60]==b'ARMd';open('/o/Image','wb').write(k)"; \
 rm -rf /r/boot/*; truncate -s 4G /o/disk.img; mke2fs -q -t ext4 -L bootbox -d /r /o/disk.img; cd /o; gzip -9 disk.img
FROM scratch
COPY --from=pack /o /
