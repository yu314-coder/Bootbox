# OpenGL for the Mac app's Linux: Mesa with the Bootbox GPU driver, whose commands go to the app over vsock (line.h).
# It is used only when the app has a renderer (setup.sh: the service bootbox-gpu); otherwise the system's own Mesa draws.
# docker buildx build --platform linux/arm64 --build-context bbgpu=engine/bbgpu --build-context line=BootboxMac/gpu --output OUT BootboxMac/guest/gpu
FROM alpine:3.20 AS build
RUN apk add --no-cache build-base meson ninja python3 py3-mako py3-packaging py3-yaml bison flex sed curl \
    libdrm-dev libx11-dev libxext-dev libxfixes-dev libxshmfence-dev libxxf86vm-dev libxrandr-dev libxcb-dev \
    libxdamage-dev expat-dev zlib-dev zstd-dev linux-headers glslang
RUN curl -fsSL -o /mesa.tar.xz https://archive.mesa3d.org/mesa-24.0.9.tar.xz && \
    echo "51aa686ca4060e38711a9e8f60c8f1efaa516baf411946ed7f2c265cd582ca4c  /mesa.tar.xz" | sha256sum -c - && tar -xf /mesa.tar.xz -C / && rm /mesa.tar.xz
COPY --from=bbgpu . /bb
RUN sed -i 's/"Bootbox GPU (WebGL2)"/"Bootbox GPU (Mac)"/' /bb/mesa/bbgpu/bbgpu_screen.c && sh /bb/mesa/apply.sh /mesa-24.0.9 && cd /mesa-24.0.9 && \
    meson setup build -Dprefix=/usr -Dlibdir=lib/bootbox-gpu -Dbuildtype=release -Dgallium-drivers=swrast,bbgpu -Dvulkan-drivers= \
      -Dplatforms=x11 -Dglx=dri -Degl=enabled -Dgbm=enabled -Dllvm=disabled -Dgles1=disabled -Dgles2=enabled \
      -Dshared-glapi=enabled -Dvalgrind=disabled -Dlibunwind=disabled -Dvideo-codecs= -Dosmesa=false \
      -Dgallium-vdpau=disabled -Dgallium-va=disabled -Dgallium-xa=disabled -Dgallium-nine=false \
      -Dgallium-opencl=disabled -Dmicrosoft-clc=disabled -Dexpat=enabled && \
    (ninja -C build -k 0 >/dev/null 2>&1 || true)
# the transport of this app instead of the one of the emulator's device
COPY --from=line line.h /mesa-24.0.9/src/gallium/drivers/bbgpu/
COPY bbgpu_dev.c bbgpu_present.c stack.c /mesa-24.0.9/src/gallium/drivers/bbgpu/
COPY driver.py /
RUN cd /mesa-24.0.9 && python3 /driver.py src/gallium/drivers/bbgpu && touch src/gallium/drivers/bbgpu/* && ninja -C build > /n.log 2>&1 || { grep -A5 'error' /n.log | cut -c1-300; exit 1; }; \
    DESTDIR=/i ninja -C build install >/dev/null && mkdir -p /out/usr/lib/bootbox-gpu/dri /out/usr/bin && \
    cp -a /i/usr/lib/bootbox-gpu/*.so* /out/usr/lib/bootbox-gpu/ && cp -L /i/usr/lib/bootbox-gpu/dri/swrast_dri.so /out/usr/lib/bootbox-gpu/dri/ && \
    ln -s swrast_dri.so /out/usr/lib/bootbox-gpu/dri/kms_swrast_dri.so && \
    find /out -type f -name '*.so*' -exec strip {} + && \
    gcc -O2 -Wall -o /out/usr/bin/bootbox-windows src/gallium/drivers/bbgpu/stack.c -lxcb && strip /out/usr/bin/bootbox-windows && ls -lR /out
FROM scratch
COPY --from=build /out /
