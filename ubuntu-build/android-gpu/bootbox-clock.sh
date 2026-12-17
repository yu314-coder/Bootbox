#!/system/bin/sh
# Clock and default route from the host, also after a resume from the saved state: the app writes
# "t:<unix time>" into the pack share (9p tag wasi1) on every start. A resumed Android still shows the time the
# state was saved at - every HTTPS certificate then looks invalid - and the guest kernel has no policy routing,
# so Android never installs a default route by itself. The share is mounted only for the read: a mounted 9p
# share blocks saving the machine state. /dev/.bbclock-hold holds an uptime (s) before which nothing is mounted.
M=/dev/.bbhost
mkdir -p $M
last=
while :; do
    sleep 5
    if [ -e /dev/.bbclock-hold ]; then
        read until < /dev/.bbclock-hold; read up rest < /proc/uptime
        [ "${up%%.*}" -lt "${until:-0}" ] && continue
        rm -f /dev/.bbclock-hold
    fi
    mount -t 9p -o trans=virtio,version=9p2000.L,msize=8192 wasi1 $M 2>/dev/null || continue
    t=
    while IFS=: read k v; do [ "$k" = t ] && t=$v; done < $M/info
    umount $M
    [ -n "$t" ] && [ "$t" != "$last" ] || continue
    last=$t
    now=$(date +%s)
    d=$((t - now))
    # only a real jump (a resume): a cold boot has its clock from the same file already
    if [ $d -gt 90 ] || [ $d -lt -90 ]; then date "@$t" >/dev/null; fi
    ip route add default via 192.168.127.1 dev eth0 2>/dev/null
done
