# Adds Rosetta to the initramfs: mounted and registered for x86-64 programs before the system's own init starts.
set -e
I=/usr/share/mkinitfs/initramfs-init
# (the start of the root= path, before /proc and the modules move to the new root)
grep -q 'cat "$ROOT"/proc/mounts 2>/dev/null | while read DEV' $I
sed -i 's/^\tcat "$ROOT"\/proc\/mounts 2>\/dev\/null | while read DEV/\tbootbox_rosetta\n&/' $I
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
F
sed -i '1r /tmp/f' $I
printf 'kernel/fs/fuse/virtiofs.ko*\nkernel/fs/binfmt_misc.ko*\n' > /etc/mkinitfs/features.d/rosetta.modules
