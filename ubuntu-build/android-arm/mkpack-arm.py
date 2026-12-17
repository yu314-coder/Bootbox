# mkpack-arm.py SNAPDIR BUILDDIR OUT.data LOADJS... : ARM Android pack (kernel, initrd, system image, user data and
# the saved machine state in one file) and its file table, written into every LOADJS given.
# SNAPDIR has efi-virtio.rom, userdata.qcow2, vm.state (capture-arm.sh); BUILDDIR has Image, initrd.gz, rootfs.bin.
import re, json, sys
snap, build, out_path, loadjs = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
order = [('/pack/Image', build + '/Image'), ('/pack/efi-virtio.rom', snap + '/efi-virtio.rom'),
         ('/pack/initrd.gz', build + '/initrd.gz'), ('/pack/rootfs.bin', build + '/rootfs.bin'),
         ('/pack/userdata.qcow2', snap + '/userdata.qcow2'), ('/pack/vm.state', snap + '/vm.state')]
off = 0; files = []
with open(out_path, 'wb') as out:
    for name, path in order:
        start = off
        with open(path, 'rb') as f:
            while True:
                b = f.read(1 << 24)
                if not b: break
                out.write(b); off += len(b)
        files.append({"filename": name, "start": start, "end": off})
for path in loadjs:
    src = open(path).read()
    m = re.search(r'"files": \[.*?\]', src, re.S)
    s = src[:m.start()] + '"files": ' + json.dumps(files) + src[m.end():]
    s = re.sub(r'"remote_package_size": \d+', '"remote_package_size": %d' % off, s)
    open(path, 'w').write(s)
print('pack', off)
