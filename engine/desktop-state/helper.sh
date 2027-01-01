# Runs outside the container from the start of the machine that gets saved. Takes the shared folders out before the
# state is saved, and after a resume sets the clock and brings them back.
f() {
while ! P=$(pidof openbox); do sleep 1; done; P=${P%% *}; R=/proc/$P/root
while [ ! -e $R/tmp/.bb-go ]; do sleep 0.2; done
nsenter -t $P -m umount /share
for m in $(awk '$3=="9p"{print $2}' /proc/mounts); do umount $m; done
sync; echo 3 > /proc/sys/vm/drop_caches
# memory the system freed still holds old contents: a program that takes nearly all of it and ends leaves zeroes, which
# are neither saved nor given memory in the app
echo 1 > /proc/sys/vm/compact_memory
dd if=/dev/zero of=/dev/null count=1 bs=$(($(awk '/^MemFree/{print $2}' /proc/meminfo) / 1024 - 40))M 2>/dev/null
grep -c 9p /proc/mounts > $R/tmp/.bb-ready
sleep 3
# Every copy of this machine continues with the same random number state: renew it first (RNDRESEEDCRNG takes fresh
# bytes from the processor's RDRAND, which the emulator fills from the device's own generator).
nsenter -t $P -m perl -e 'open(F,">","/dev/urandom"); ioctl(F,0x5207,0) and print "ok\n"' > $R/tmp/.bb-reseed 2>&1
n=0; while [ $n -lt 100 ]; do mount -t 9p -o trans=virtio,version=9p2000.L wasi1 /mnt 2>/dev/null && break; sleep 0.2; n=$((n+1)); done
t=$(sed -n 's/^t://p' /mnt/info); [ -n "$t" ] && date -s "@$t" > /dev/null
c=$(sed -n 's/^cpus://p' /mnt/info); z=$(sed -n 's/^size://p' /mnt/info)
umount /mnt
if [ -n "$c" ]; then for i in 7 6 5 4 3 2 1; do [ $i -ge $c ] && echo 0 > $R/sys/devices/system/cpu/cpu$i/online; done; fi
nsenter -t $P -m sh -c 'mkdir -p /run/bb; mount -t 9p -o trans=virtio,version=9p2000.L,sync,dirsync,access=client,msize=524288 wasi0 /run/bb && mount --bind /run/bb/share /share; umount /run/bb; ip neigh flush all 2>/dev/null; cut -d" " -f1 /proc/uptime > /tmp/.bb-resumed'
# the processor and memory display at the top right: started again for its list of cores and its place on the new screen
nsenter -t $P -m -p -u -i env PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin HOME=/root DISPLAY=:0 LC_ALL=C.UTF-8 sh -c 'pkill -x conky; cd /; (sleep 2; bootbox-conky >/tmp/conky.log 2>&1) &' </dev/null >/dev/null 2>&1
[ -n "$z" ] && nsenter -t $P -m env PATH=/usr/local/bin:/usr/bin:/bin DISPLAY=:0 bb-size $z > $R/tmp/.bb-size 2>&1
# the browser starts ahead of its first use 20 s from now (a start from scratch waits 120 s for the desktop to settle)
(sleep 20; nsenter -t $P -m -p pkill -f 'sleep 120') &
B=/share/.bootbox
[ -f $R$B/start.sh ] && exec nsenter -t $P -m -p -u -i sh -c "sh $B/agent.sh </dev/null >/dev/null 2>&1"
}
