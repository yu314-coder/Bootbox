# What fits the system to the Mac app: part of a new disk (setup.sh), and written over a disk of an earlier version at its
# next start (rosetta-init.sh), which keeps everything else on it as it is. $R is where the system's files are.
set -e
# At every start: the disk fills the space the app gave it, the clock follows the Mac's time zone, and the desktop gets its
# directory for sockets (sound needs it; nothing else makes one, as the user is not logged in through PAM).
cat > $R/etc/init.d/bootbox <<'S'
#!/sbin/openrc-run
description="Adapts the system to the Mac app"
depend() { need localmount; before display-manager; }
start() {
	resize2fs /dev/vda >/dev/null 2>&1
	z=$(sed -n 's/.*bootbox.tz=\([^ ]*\).*/\1/p' /proc/cmdline)
	[ -n "$z" ] && [ -f "/usr/share/zoneinfo/$z" ] && ln -sf "/usr/share/zoneinfo/$z" /etc/localtime
	# OpenGL on the Mac's GPU when the app offers it; without the file every program finds the system's own Mesa, which
	# draws on the processor cores. Decided at each start: the same disk may be used on another Mac.
	# The disk only has a link into /run: a list on the disk, cut short by a power failure, would leave every program of the
	# next start without its libraries, while a link to nothing means the system's own.
	p=/etc/ld-musl-$(apk --print-arch).path; [ -L $p ] || ln -sf /run/bootbox-libraries $p
	modprobe vmw_vsock_virtio_transport 2>/dev/null
	bootbox-windows --check && echo /usr/lib/bootbox-gpu:/lib:/usr/local/lib:/usr/lib > /run/libraries && mv /run/libraries /run/bootbox-libraries
	# A Retina screen has two pixels to a point: the desktop is drawn twice as large (its own default, which the
	# appearance settings can change).
	s=$(sed -n 's/.*bootbox.scale=\([1-3]\).*/\1/p' /proc/cmdline); c=/etc/xdg/xfce4/xfconf/xfce-perchannel-xml
	sed -i "s/\(WindowScalingFactor.*value=\"\)[0-9]/\1${s:-1}/" $c/xsettings.xml
	[ "${s:-1}" = 1 ] && t=Default || t=Default-xhdpi
	sed -i "s/\(\"theme\".*value=\"\)[^\"]*/\1$t/" $c/xfwm4.xml
	# (the window manager writes its "auto" into the user's settings; that one draws the whole screen through OpenGL)
	u=/home/bootbox/.config/xfce4/xfconf/xfce-perchannel-xml/xfwm4.xml
	[ -f $u ] && sed -i 's/\(name="vblank_mode" type="string" value="\)auto"/\1off"/' $u
	echo "export XCURSOR_SIZE=$((24 * ${s:-1}))" > /run/bootbox-session
	mkdir -p /run/user/1000; chown bootbox:bootbox /run/user/1000; chmod 700 /run/user/1000
	return 0
}
S
chmod +x $R/etc/init.d/bootbox
# The X server draws the desktop itself, without OpenGL: with the GPU's Mesa it would draw into memory the display never shows.
mkdir -p $R/etc/X11/xorg.conf.d; cat > $R/etc/X11/xorg.conf.d/20-bootbox.conf <<'S'
Section "Device"
	Identifier "Display"
	Driver "modesetting"
	Option "AccelMethod" "none"
EndSection
S
# Tells the app where windows are, so that the GPU's frames appear in them.
mkdir -p $R/etc/xdg/autostart; cat > $R/etc/xdg/autostart/bootbox-windows.desktop <<'S'
[Desktop Entry]
Type=Application
Name=Bootbox window helper
Exec=bootbox-windows
NoDisplay=true
S
mkdir -p $R/etc/xdg/xfce4/xfconf/xfce-perchannel-xml
cat > $R/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xsettings.xml <<'S'
<?xml version="1.0" encoding="UTF-8"?>
<channel name="xsettings" version="1.0">
  <property name="Net" type="empty">
    <property name="ThemeName" type="string" value="Adwaita-dark"/>
    <property name="IconThemeName" type="string" value="Papirus"/>
  </property>
  <property name="Gdk" type="empty">
    <property name="WindowScalingFactor" type="int" value="1"/>
  </property>
</channel>
S
cat > $R/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xfwm4.xml <<'S'
<?xml version="1.0" encoding="UTF-8"?>
<channel name="xfwm4" version="1.0">
  <property name="general" type="empty">
    <property name="theme" type="string" value="Default"/>
    <property name="vblank_mode" type="string" value="off"/>
  </property>
</channel>
S
echo '[ -f /run/bootbox-session ] && . /run/bootbox-session' > $R/etc/profile.d/bootbox.sh
grep -q vmw_vsock $R/etc/modules || echo vmw_vsock_virtio_transport >> $R/etc/modules
# (the mark last, once everything else is really on the disk)
sync; echo 2 > $R/etc/bootbox-version
