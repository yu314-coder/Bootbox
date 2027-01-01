#!/usr/bin/env python3
"""capture.py QEMU PACK XRANDR OUT [RAM] [CORES] : starts the Linux desktop natively and saves the running machine, which the app continues

QEMU    qemu-system-x86_64 8.2.0 for this computer, built from ../qemu-wasm's sources with hw/misc/bbgpu.c and without the
        9p migration blocker (helper.sh disconnects the shared folders before the state is saved)
PACK    writable folder with the files of the desktop image (bios-256k.bin, bzImage, rootfs.bin, ...)
XRANDR  an xrandr program for the guest (Alpine 3.20, x86_64)
RAM     the guest's memory in MB: 1536, or 896 for the image iPhones get
CORES   8, or 4 for iPhones (fewer are possible when it continues, more are not)

The devices, their order, the memory size and the processor features must be the ones run.js gives the app's machine.
"""
import atexit, json, os, re, shutil, socket, subprocess, sys, tempfile, threading, time
qemu, pack, xrandr, out = [os.path.abspath(a) for a in sys.argv[1:5]]
RAM, CORES, SETTLE = (sys.argv[5] if len(sys.argv) > 5 else "1536") + "M", sys.argv[6] if len(sys.argv) > 6 else "8", 35
here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); share = tmp + "/share"; os.makedirs(share)
shutil.copy(here + "/helper.sh", pack + "/pre.sh"); shutil.copy(here + "/bb-size", share); shutil.copy(xrandr, share + "/xrandr")
open(pack + "/info", "w").write("t:%d\nm:share\nn:02:00:00:00:00:01\n" % time.time())
features = "xsave xsaveopt ssse3 sse4.1 sse4.2 popcnt aes pclmulqdq sha-ni movbe abm bmi1 bmi2 adx rdseed avx avx2 fma f16c".split()
# the image's own kernel command line, with the helper started before the system
append = ('nohz=on console=ttyS0,115200n8 root=/dev/vda rootwait ro quiet loglevel=4 nowatchdog nosoftlockup audit=0 tsc=reliable '
          'no_timer_check cryptomgr.notests random.trust_cpu=on QEMU_MODE=1 init=/bin/sh -- -c "mount -t 9p -o '
          'trans=virtio,version=9p2000.L wasi1 /mnt; . /mnt/pre.sh; umount /mnt; f >/dev/null 2>&1 & exec /sbin/tini -- /sbin/init"')
qmp_path = tmp + "/qmp"
# The network runs in a second process, so that its state does not become part of the machine's.
net = subprocess.Popen([qemu, "-M", "none", "-display", "none", "-monitor", "none", "-serial", "none",
    "-netdev", "socket,id=s,listen=127.0.0.1:18899",
    "-netdev", "user,id=u,net=192.168.127.0/24,host=192.168.127.1,dhcpstart=192.168.127.3,dns=192.168.127.2",
    "-netdev", "hubport,id=h0,hubid=0,netdev=s", "-netdev", "hubport,id=h1,hubid=0,netdev=u"])
atexit.register(net.kill); time.sleep(1)
vm = subprocess.Popen([qemu, "-nographic", "-cpu", "qemu64,+rdrand,model-id=Bootbox x86-64 (emulated in WebAssembly)," +
    ",".join("+" + f for f in features), "-m", RAM, "-accel", "tcg,tb-size=256,thread=multi", "-smp", CORES, "-L", pack + "/",
    "-drive", "if=virtio,format=raw,file=%s/rootfs.bin,snapshot=on" % pack, "-kernel", pack + "/bzImage", "-append", append,
    "-virtfs", "local,path=%s,mount_tag=wasi0,security_model=none,id=wasi0" % tmp,
    "-virtfs", "local,path=%s,mount_tag=wasi1,security_model=none,id=wasi1" % pack,
    "-netdev", "socket,id=vmnic,connect=127.0.0.1:18899",
    "-device", "virtio-net-pci,netdev=vmnic,mac=02:00:00:00:00:01,host_mtu=65520",
    "-device", "bbgpu", "-vga", "none", "-device", "virtio-gpu-pci,xres=1024,yres=768", "-device", "virtio-tablet-pci",
    "-device", "virtio-keyboard-pci", "-qmp", "unix:%s,server,nowait" % qmp_path],
    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
atexit.register(vm.kill)
console = bytearray()
def reader():
    while (d := os.read(vm.stdout.fileno(), 4096)): console.extend(d)
threading.Thread(target=reader, daemon=True).start()
def text(start=0): return console[start:].decode(errors="replace")
def wait(pattern, seconds, start=0):
    end = time.time() + seconds
    while time.time() < end and vm.poll() is None:
        if re.search(pattern, text(start)): return
        time.sleep(.1)
    sys.exit("no '%s' on the console:\n%s" % (pattern, text()[-3000:]))
def send(line):
    for i in range(0, len(line), 200):
        vm.stdin.write(line[i:i + 200].encode()); vm.stdin.flush(); time.sleep(.05)
def sh(line, seconds=60):
    start = len(console); send(line + "; echo DO''NE\n"); wait("DONE", seconds, start); return text(start)
def qmp(command, **arguments):
    ctl.write(json.dumps({"execute": command, "arguments": arguments}) + "\n"); ctl.flush()
    while True:
        r = json.loads(ctl.readline())
        if "error" in r: sys.exit(str(r))
        if "return" in r: return r["return"]
wait("localhost:/# ", 180)
s = socket.socket(socket.AF_UNIX); s.connect(qmp_path); ctl = s.makefile("rw"); ctl.readline(); qmp("qmp_capabilities")
time.sleep(SETTLE)
sh("cp /share/xrandr /share/bb-size /usr/local/bin/; chmod 755 /usr/local/bin/xrandr /usr/local/bin/bb-size")
sh("echo nameserver 192.168.127.1 > /etc/resolv.conf")
qmp("screendump", filename=out + ".ppm")
qmp("migrate-set-parameters", **{"max-bandwidth": 20000000000, "downtime-limit": 5000})
start = len(console)
send("cd /; clear; touch /tmp/.bb-go; while [ ! -e /tmp/.bb-ready ]; do sleep 0.1; done; cat /tmp/.bb-ready; echo SA''VE\n")
wait("SAVE", 30, start)
if not re.search(r"(?<!\d)0\r?\nSAVE", text(start)): sys.exit("a shared folder is still connected")
# saved while it runs (not stopped first), so that it also continues running
qmp("migrate", uri="file:" + out)
while (r := qmp("query-migrate")).get("status") not in ("completed", "failed"): time.sleep(.05)
print(r["status"], os.path.getsize(out), "bytes;", out + ".ppm shows the desktop"); qmp("quit")
