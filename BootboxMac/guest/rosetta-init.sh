# Adds to the initramfs, before the system's own init starts: Rosetta, mounted and registered for x86-64 programs, and the
# parts of this version for a disk of an earlier one (system.sh and the GPU driver).
set -e
I=/usr/share/mkinitfs/initramfs-init
# (the start of the root= path, before /proc and the modules move to the new root)
grep -q 'cat "$ROOT"/proc/mounts 2>/dev/null | while read DEV' $I
sed -i 's/^\tcat "$ROOT"\/proc\/mounts 2>\/dev\/null | while read DEV/\tbootbox_rosetta\n\tbootbox_update\n&/' $I
[ $(grep -c '^[[:space:]]*bootbox_rosetta$' $I) = 1 ]
cat > /tmp/f <<'F'
bootbox_rosetta() {
	modprobe -q virtiofs; modprobe -q binfmt_misc; mkdir -p /ros
	mount -t virtiofs rosetta /ros 2>/dev/null || return 0
	mount -t binfmt_misc none /proc/sys/fs/binfmt_misc 2>/dev/null
	[ -e /proc/sys/fs/binfmt_misc/register ] || { mkdir -p /bf; mount -t binfmt_misc none /bf; }
	for r in /proc/sys/fs/binfmt_misc/register /bf/register; do
		[ -e $r ] && printf '%s' ':rosetta:M::\x7fELF\x02\x01\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x00\x3e\x00:\xff\xff\xff\xff\xff\xfe\xfe\x00\xff\xff\xff\xff\xff\xff\xff\xff\xfe\xff\xff\xff:/ros/rosetta:OCF' > $r && break
	done
}
bootbox_update() {
	[ "$(cat $sysroot/etc/bootbox-version 2>/dev/null)" = 2 ] || [ ! -d $sysroot/etc/init.d ] && return 0
	mount -o remount,rw $sysroot && tar -xzf /usr/share/bootbox.tar.gz -C $sysroot && R=$sysroot sh /usr/share/bootbox.sh && sync
}
F
sed -i '1r /tmp/f' $I
printf 'kernel/fs/fuse/virtiofs.ko*\nkernel/fs/binfmt_misc.ko*\n' > /etc/mkinitfs/features.d/rosetta.modules
printf '/usr/share/bootbox.tar.gz\n/usr/share/bootbox.sh\n' > /etc/mkinitfs/features.d/rosetta.files
