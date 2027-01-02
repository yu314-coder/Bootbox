#!/system/bin/sh
# app : installs, lists, opens and removes apps, for people at a terminal
S=/data/media/0
usage() {
  cat <<X
app install                choose from the app packages in Shared and Download
app install FILE|ADDRESS   install .apk, .apks or .xapk files, or download and install one
app list                   the apps you installed    (app list all: every app)
app open NAME              start an app
app remove NAME            uninstall an app
NAME is the package name or a part of it that only one app has.
X
}
fail() { echo "$*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || exec su 0 /system/bin/app "$@"

reason() {
  case "$1" in
    *NO_MATCHING_ABIS*) echo "It has no ARM64 version." ;;
    *OLDER_SDK*) echo "It needs a newer Android than 12." ;;
    *UPDATE_INCOMPATIBLE*) echo "The same app with another signature is installed: remove that one first." ;;
    *VERSION_DOWNGRADE*) echo "A newer version is installed: remove that one first." ;;
    *MISSING_SPLIT*) echo "It is one part of an app that comes in several: use its .apks or .xapk file." ;;
    *INSUFFICIENT_STORAGE*) echo "Android's storage is full." ;;
    *) echo "$1" | grep -v '^avc:' | tail -2 ;;
  esac
}
put() {   # file, name to show
  echo "Installing $2"
  o=$(bootbox-install "$1" 2>&1) && echo "Done." || { echo "Not installed. $(reason "$o")" >&2; return 1; }
}
one() {
  case "$1" in
    http://*|https://*)
      t=/data/local/tmp/app.$$; n=${1%%\?*}; n=${n##*/}; mkdir -p $t; trap 'rm -rf $t' EXIT
      echo "Downloading ${n:-$1}"
      CLASSPATH=/system/product/app/Terminal/Terminal.apk app_process /system/bin com.bootbox.terminal.Fetch "$1" $t/file || exit 1
      # by what is inside: an app package has its manifest at the top, a set of them has packages
      l=$(unzip -l $t/file 2>/dev/null) || fail "This address does not lead to an app package."
      case "$l" in *AndroidManifest.xml*) mv $t/file $t/a.apk; f=$t/a.apk ;; *.apk*) mv $t/file $t/a.apks; f=$t/a.apks ;; *) fail "This address does not lead to an app package." ;; esac
      put $f "${n:-the app}" ;;
    *) [ -f "$1" ] || fail "There is no file $1"
      put "$(realpath "$1")" "${1##*/}" ;;
  esac
}
choose() {
  set --; for f in $S/Shared/*.apk $S/Shared/*.apks $S/Shared/*.xapk $S/Download/*.apk $S/Download/*.apks $S/Download/*.xapk; do [ -f "$f" ] && set -- "$@" "$f"; done
  [ $# -gt 0 ] || fail "There is no app package in Shared or Download. The folder Shared is the one the Mac app shows with System > Show Shared Folder."
  i=0; for f; do i=$((i+1)); echo "$i) ${f#$S/}"; done
  echo -n "Number: "; read -r n
  case "$n" in ''|*[!0-9]*) exit 1 ;; esac
  [ "$n" -ge 1 ] && [ "$n" -le $# ] || exit 1
  shift $((n-1)); one "$1"
}
find_app() {
  a=$(pm list packages | sed 's/^package://'); e=$(echo "$a" | grep -xF -- "$1")
  # an app whose name ends with the word, before those that only have it somewhere
  [ -n "$e" ] || { e=$(echo "$a" | grep -i -- "\.$1\$"); [ "$(echo "$e" | wc -l)" = 1 ] || e=; }
  [ -n "$e" ] || e=$(pm list packages -3 | sed 's/^package://' | grep -iF -- "$1"); [ -n "$e" ] || e=$(echo "$a" | grep -iF -- "$1")
  [ -n "$e" ] || fail "No app has “$1” in its name. app list shows them."
  [ "$(echo "$e" | wc -l)" = 1 ] || { echo "Which one?" >&2; echo "$e" >&2; exit 1; }
  echo "$e"
}
c=$1; [ $# -gt 0 ] && shift
case "$c" in
  install|add) [ $# -gt 0 ] || { choose; exit; }; r=0; for x; do (one "$x") || r=1; done; exit $r ;;
  list) [ "$1" = all ] && pm list packages | sed 's/^package://' | sort || { l=$(pm list packages -3 | sed 's/^package://' | sort); echo "${l:-No apps installed yet.}"; } ;;
  open) [ -n "$1" ] || { usage; exit 1; }; p=$(find_app "$1") || exit 1
    monkey -p "$p" -c android.intent.category.LAUNCHER 1 >/dev/null 2>&1 || fail "$p has nothing to open." ;;
  remove|uninstall) [ -n "$1" ] || { usage; exit 1; }; p=$(find_app "$1") || exit 1
    # an app of the system itself stays: Android restarts when such a removal is tried
    pm path "$p" | grep -q ':/data/app/' || fail "$p belongs to the system and stays."
    echo "Removing $p"; pm uninstall "$p" >/dev/null 2>&1 && echo "Done." || fail "$p could not be removed." ;;
  welcome) printf '\033[1mAndroid %s\033[0m, root shell. \033[36mapp\033[0m installs and removes apps: \033[36mapp install\033[0m FILE or ADDRESS, \033[36mapp help\033[0m.\n' "$(getprop ro.build.version.release)" ;;
  *) usage ;;
esac
