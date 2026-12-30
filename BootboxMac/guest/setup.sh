set -e

printf 'auto lo\niface lo inet loopback\nauto eth0\niface eth0 inet dhcp\n' > /etc/network/interfaces
printf '/dev/vda / ext4 rw,noatime 0 1\nshared /home/bootbox/Shared virtiofs rw,nofail 0 0\n' > /etc/fstab
adduser -D -s /bin/bash bootbox; for g in wheel video input audio; do addgroup bootbox $g; done; echo '%wheel ALL=(ALL) NOPASSWD: ALL' > /etc/sudoers.d/wheel; passwd -d bootbox
# In .bashrc, not .bash_profile: a shell started through Rosetta does not see that it is a login shell.
cat > /home/bootbox/.bashrc <<'P'
if [ "$(tty)" = /dev/tty1 ] && [ -z "$DISPLAY" ]; then . /etc/profile; exec startx >/tmp/startx.log 2>&1; fi
P
echo '. ~/.bashrc' > /home/bootbox/.bash_profile
echo 'exec dbus-launch --exit-with-session startxfce4' > /home/bootbox/.xinitrc; mkdir -p /home/bootbox/Shared; chown -R bootbox:bootbox /home/bootbox
cat > /etc/inittab <<'P'
::sysinit:/sbin/openrc sysinit
::sysinit:/sbin/openrc boot
::wait:/sbin/openrc default
tty1::respawn:/bin/login -f bootbox
hvc0::respawn:/bin/login -f root
::ctrlaltdel:/sbin/reboot
::shutdown:/sbin/openrc shutdown
P
echo hvc0 >> /etc/securetty
for s in devfs dmesg udev udev-trigger; do rc-update add $s sysinit; done
for s in modules hwclock sysctl hostname bootmisc networking syslog; do rc-update add $s boot; done
for s in dbus elogind udev-settle; do rc-update add $s default || true; done
for s in mount-ro killprocs savecache; do rc-update add $s shutdown; done
printf 'virtio_gpu\nvirtio_input\nvirtio_snd\nvirtiofs\n' > /etc/modules
