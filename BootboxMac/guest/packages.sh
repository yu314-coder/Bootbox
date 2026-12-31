set -e
apk add --no-cache alpine-base openrc e2fsprogs dbus dbus-x11 elogind polkit-elogind eudev udev-init-scripts \
 xorg-server xf86-input-libinput xinit mesa-dri-gallium mesa-gl xfce4 xfce4-terminal xfce4-taskmanager mousepad font-dejavu \
 adwaita-icon-theme firefox python3 py3-pip bash sudo curl openssh-client pipewire wireplumber pipewire-pulse pipewire-alsa alsa-utils pavucontrol papirus-icon-theme tzdata e2fsprogs-extra spice-vdagent
