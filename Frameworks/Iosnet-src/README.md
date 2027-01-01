# Iosnet.xcframework source

`iosnet.go` is the source of `Frameworks/Iosnet.xcframework` — the in-app user-space network stack
(gVisor via gvisor-tap-vsock) that gives the QEMU guests real TCP/IP, bridges the guest's VNC display
(`/vnc`) and, since 1.1, the Android guest's adbd (`/adb`, used by the Android Shell pane).

It is package `iosnet` of the container2wasm module (`c2w-src/`, not tracked here). To rebuild, put it at
`c2w-src/iosnet/iosnet.go` and follow the commands at the top of the file (gomobile bind, iOS + simulator).

`dhcp-mtu.patch` is applied to gvisor-tap-vsock first: the stack takes packets of up to 64 KB, but its DHCP
answer keeps saying 1500. The Linux guests get the large size from their network card (`host_mtu` in
`Bootbox/web/vendor/qemu/run.js`); Android and imported PC systems stay at 1500.

`time-wait.patch`, also for gvisor-tap-vsock: a connection that the host closed first was kept for 60 seconds, and a
new one from the same port of the guest got no answer until then (a request now and then that hung for 30-65 seconds).
