#!/system/bin/sh
# app : installs, lists, opens and removes apps in the Android guest, for people at a terminal.
# Bootbox puts it into /system/bin at every start of Android (js/apps/emulator.js), with android-fetch.dex for
# downloads, as Android has no such program of its own (source: BootboxMac/guest/android/terminal, Fetch.java).
S=/data/media/0; T=/data/local/tmp/app.$$
usage() {
  cat <<X
app install                choose from the app packages in Download
app install FILE|ADDRESS   install an .apk, .apks or .xapk file, or download one and install it
app list                   the apps you installed    (app list all: every app)
app open NAME              start an app
app remove NAME            uninstall an app
NAME is the package name or a part of it that only one app has.
Files you put into Bootbox > Shared in the iPad's Files app appear in Download.
X
}
fail() { echo "$*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || exec su 0 /system/bin/app "$@"

reason() {
  case "$1" in
    *NO_MATCHING_ABIS*) echo "It has no ARM64 version." ;;
    *OLDER_SDK*) echo "It needs a newer Android than $(getprop ro.build.version.release)." ;;
    *UPDATE_INCOMPATIBLE*) echo "The same app with another signature is installed: remove that one first." ;;
    *VERSION_DOWNGRADE*) echo "A newer version is installed: remove that one first." ;;
    *MISSING_SPLIT*) echo "It is one part of an app that comes in several: use its .apks or .xapk file." ;;
    *INSUFFICIENT_STORAGE*) echo "Android's storage is full." ;;
    *) echo "$1" | grep -v '^avc:' | tail -n 2 ;;
  esac
}
parts() {   # a set of split packages as one plain zip file; parts for other processors stay out
  mkdir -p $T/set; unzip -q -o "$1" -d $T/set || { echo "This file is not a set of app packages."; return 1; }
  set --; for a in $(find $T/set -name '*.apk' | tr ' ' '?' | sort); do
    case "${a##*/}" in *armeabi*|*x86*|*mips*) continue ;; universal.apk) set -- "$a"; break ;; esac; set -- "$@" "$a"; done
  [ $# -gt 0 ] || { echo "There is no app package in this file."; return 1; }
  id=$(pm install-create -r -g | sed -n 's/.*\[\([0-9]*\)\].*/\1/p'); [ -n "$id" ] || { echo "Android did not start the installation."; return 1; }
  i=0; for a; do i=$((i+1)); pm install-write -S $(stat -c %s "$a") $id part$i.apk - < "$a" >/dev/null || { pm install-abandon $id >/dev/null; echo "A part could not be read."; return 1; }; done
  pm install-commit $id || return 1
  [ -d $T/set/Android/obb ] && cp -r $T/set/Android/obb/. $S/Android/obb/
  return 0
}
put() {   # file, name to show
  echo "Installing $2 (this can take a minute)"
  l=$(unzip -l "$1" 2>/dev/null) || { echo "Not installed. $2 is not an app package." >&2; return 1; }
  case "$l" in
    *AndroidManifest.xml*) o=$(pm install -r -g -S $(stat -c %s "$1") < "$1" 2>&1) ;;
    *.apk*) o=$(parts "$1" 2>&1) ;;
    *) echo "Not installed. $2 is not an app package." >&2; return 1 ;;
  esac && echo "Done." || { echo "Not installed. $(reason "$o")" >&2; return 1; }
}
one() {   # runs in a shell of its own, which takes its temporary files with it
  trap 'rm -rf $T' EXIT; trap 'exit 1' INT TERM HUP; mkdir -p $T
  case "$1" in
    http://*|https://*)
      n=${1%%\?*}; n=${n%/}; n=${n##*/}; echo "Downloading ${n:-$1}"
      CLASSPATH=/system/framework/bootbox-fetch.dex app_process /system/bin com.bootbox.terminal.Fetch "$1" $T/file || exit 1
      put $T/file "${n:-the app}" ;;
    *) f=$1; [ -f "$f" ] || f=$S/Download/$1; [ -f "$f" ] || fail "There is no file $1"
      put "$f" "${1##*/}" ;;
  esac
}
choose() {
  set --; for f in $S/Download/*.apk $S/Download/*.apks $S/Download/*.xapk; do [ -f "$f" ] && set -- "$@" "$f"; done
  [ $# -gt 0 ] || fail "There is no app package in Download. Put one into Bootbox > Shared in the iPad's Files app, or use app install ADDRESS."
  i=0; for f; do i=$((i+1)); echo "$i) ${f##*/}"; done
  echo -n "Number: "; read -r n
  case "$n" in ''|*[!0-9]*) exit 1 ;; esac
  [ "$n" -ge 1 ] && [ "$n" -le $# ] || exit 1
  shift $((n-1)); (one "$1")
}
find_app() {
  a=$(pm list packages | sed 's/^package://'); e=$(echo "$a" | grep -xF -- "$1")
  # an app whose name ends with the word, before those that only have it somewhere
  [ -n "$e" ] || { e=$(echo "$a" | grep -i -- "\.$1\$"); [ "$(echo "$e" | wc -l)" = 1 ] || e=; }
  [ -n "$e" ] || e=$(pm list packages -3 | sed 's/^package://' | grep -iF -- "$1"); [ -n "$e" ] || e=$(echo "$a" | grep -iF -- "$1")
  [ -n "$e" ] || fail "No app has \"$1\" in its name. app list shows them."
  [ "$(echo "$e" | wc -l)" = 1 ] || { echo "Which one?" >&2; echo "$e" >&2; exit 1; }
  echo "$e"
}
c=$1; [ $# -gt 0 ] && shift
case "$c" in
  install|add) [ $# -gt 0 ] || { choose; exit; }; r=0; for x; do (one "$x") || r=1; done; exit $r ;;
  list) [ "$1" = all ] && pm list packages | sed 's/^package://' | sort || { l=$(pm list packages -f | sed -n 's/^package:\/data\/app\/.*=//p' | grep -vxE 'com.bootbox.web|app.lawnchair' | sort); echo "${l:-No apps installed yet.}"; } ;;
  open) [ -n "$1" ] || { usage; exit 1; }; p=$(find_app "$1") || exit 1
    m=$(cmd package resolve-activity --brief -a android.intent.action.MAIN -c android.intent.category.LAUNCHER "$p" | tail -n 1)
    case "$m" in */*) am start -n "$m" >/dev/null 2>&1 || fail "$p did not open." ;; *) fail "$p has nothing to open." ;; esac ;;
  remove|uninstall) [ -n "$1" ] || { usage; exit 1; }; p=$(find_app "$1") || exit 1
    # an app of the system itself stays: Android restarts when such a removal is tried
    pm path "$p" | grep -q ':/data/app/' || fail "$p belongs to the system and stays."
    echo "Removing $p"; pm uninstall "$p" >/dev/null 2>&1 && echo "Done." || fail "$p could not be removed." ;;
  *) usage ;;
esac
