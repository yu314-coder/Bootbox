#!/system/bin/sh
# SurfaceFlinger composes every layer on the GPU: the apps' buffers are textures there, and the hardware composer of this
# system would compose them on the processor from memory the GPU never wrote. A call during SurfaceFlinger's start can be
# lost, so it is repeated as the system settles; 1004 repaints.
until service check SurfaceFlinger | grep -q found; do sleep 0.2; done
for d in 0 2 5 15; do
    sleep $d
    service call SurfaceFlinger 1008 i32 1 >/dev/null
    service call SurfaceFlinger 1004 >/dev/null 2>&1
done
