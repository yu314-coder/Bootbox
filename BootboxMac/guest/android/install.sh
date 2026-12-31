#!/system/bin/sh
# bootbox-install FILE : installs an app package, or a set of split packages (.apks, .xapk, .apkm as plain zip files)
f=$1; t=/data/local/tmp/install.$$; trap 'rm -rf $t' EXIT; mkdir -p $t
case "$f" in
  *.apk) cp "$f" $t/base.apk && pm install -r -g $t/base.apk; exit ;;
esac
unzip -q -o "$f" -d $t || { echo "This file is not a set of app packages."; exit 1; }
# Parts for other processors stay out; when a universal package is there, it is enough.
set --; for a in $(find $t -name '*.apk' | tr ' ' '?' | sort); do
  case "${a##*/}" in *armeabi*|*x86*|*mips*) continue ;; universal.apk) set -- "$a"; break ;; esac; set -- "$@" "$a"; done
[ $# -gt 0 ] || { echo "There is no app package in this file."; exit 1; }
id=$(pm install-create -r -g | sed -n 's/.*\[\([0-9]*\)\].*/\1/p'); [ -n "$id" ] || { echo "Android did not start the installation."; exit 1; }
i=0; for a; do i=$((i+1)); pm install-write -S $(stat -c %s "$a") $id part$i.apk "$a" >/dev/null || { pm install-abandon $id >/dev/null; echo "A part could not be read."; exit 1; }; done
pm install-commit $id || exit 1
[ -d $t/Android/obb ] && cp -r $t/Android/obb/. /data/media/0/Android/obb/
exit 0
