set -e

printf 'auto lo\niface lo inet loopback\nauto eth0\niface eth0 inet dhcp\n' > /etc/network/interfaces
printf '/dev/vda / ext4 rw,noatime 0 1\nshared /home/bootbox/Shared virtiofs rw,nofail 0 0\n' > /etc/fstab
adduser -D -s /bin/bash bootbox; for g in wheel video input audio; do addgroup bootbox $g; done; echo '%wheel ALL=(ALL) NOPASSWD: ALL' > /etc/sudoers.d/wheel; passwd -d bootbox
# In .bashrc, not .bash_profile: a shell started through Rosetta does not see that it is a login shell.
cat > /home/bootbox/.bashrc <<'P'
if [ "$(tty)" = /dev/tty1 ] && [ -z "$DISPLAY" ]; then . /etc/profile; export XDG_RUNTIME_DIR=/run/user/1000; exec startx >/tmp/startx.log 2>&1; fi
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
# At every start: the disk fills the space the app gave it, the clock follows the Mac's time zone, and the desktop gets its
# directory for sockets (sound needs it; nothing else makes one, as the user is not logged in through PAM).
cat > /etc/init.d/bootbox <<'S'
#!/sbin/openrc-run
description="Adapts the system to the Mac app"
depend() { need localmount; before display-manager; }
start() {
	resize2fs /dev/vda >/dev/null 2>&1
	z=$(sed -n 's/.*bootbox.tz=\([^ ]*\).*/\1/p' /proc/cmdline)
	[ -n "$z" ] && [ -f "/usr/share/zoneinfo/$z" ] && ln -sf "/usr/share/zoneinfo/$z" /etc/localtime
	mkdir -p /run/user/1000; chown bootbox:bootbox /run/user/1000; chmod 700 /run/user/1000
	return 0
}
S
chmod +x /etc/init.d/bootbox; rc-update add bootbox boot
mkdir -p /etc/xdg/xfce4/xfconf/xfce-perchannel-xml
cat > /etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xsettings.xml <<'S'
<?xml version="1.0" encoding="UTF-8"?>
<channel name="xsettings" version="1.0">
  <property name="Net" type="empty">
    <property name="ThemeName" type="string" value="Adwaita-dark"/>
    <property name="IconThemeName" type="string" value="Papirus"/>
  </property>
</channel>
S
# The panel's starters: the programs themselves, not the "preferred application" entries, which have no icon here.
d=/usr/share/applications; x=/etc/xdg/xfce4/panel/default.xml
for p in xfce4-terminal-emulator:xfce4-terminal xfce4-file-manager:thunar xfce4-web-browser:firefox; do
  f=$(ls $d | grep -m1 -E "(^|\.)${p#*:}\.desktop$"); [ -n "$f" ]; sed -i "s/value=\"${p%%:*}\.desktop\"/value=\"$f\"/" $x
done
# Their files where the panel looks first: its search through the menu finds nothing under Rosetta.
sed -n 's/.*name="plugin-\([0-9]*\)" type="string" value="launcher".*/\1/p' $x | while read -r n; do
  f=$(grep -A4 "name=\"plugin-$n\" type=\"string\" value=\"launcher\"" $x | sed -n 's/.*value="\(.*\.desktop\)".*/\1/p' | head -1)
  mkdir -p /home/bootbox/.config/xfce4/panel/launcher-$n; cp $d/$f /home/bootbox/.config/xfce4/panel/launcher-$n/
done; chown -R bootbox:bootbox /home/bootbox/.config; [ "$(ls /home/bootbox/.config/xfce4/panel | wc -l)" = 4 ]
# The app's "Shut Down" arrives on the second console (the virtual machine's power button has no driver in this kernel).
cat > /usr/libexec/bootbox-control <<'S'
#!/bin/sh
[ -c /dev/hvc1 ] || exec sleep 3600
stty -F /dev/hvc1 raw -echo 2>/dev/null
while read -r c; do [ "$c" = poweroff ] && poweroff; done < /dev/hvc1
S
chmod +x /usr/libexec/bootbox-control; echo '::respawn:/usr/libexec/bootbox-control' >> /etc/inittab
