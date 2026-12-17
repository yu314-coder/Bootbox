#!/bin/sh
# aprep.sh : make the booted Android snapshot-ready (run inside qemub after boot_completed)
A="adb -s 127.0.0.1:6555"
$A root >/dev/null 2>&1; sleep 4; adb connect 127.0.0.1:6555 >/dev/null; sleep 2
# direct touch (v12): the virtio-multitouch event node (same as gpu_config.sh does at boot in newer images)
$A shell 'for e in /sys/class/input/event*; do n=${e##*/}; case "$(cat $e/device/name)" in *Virtio*) ;; *) continue;; esac; \
  [ -e /dev/input/$n ] && continue; IFS=: read ma mi < $e/dev; mknod -m 666 /dev/input/$n c $ma $mi; \
  chown root:input /dev/input/$n; chmod 660 /dev/input/$n; done; sleep 2; dumpsys input | grep -c "QEMU Virtio MultiTouch"'
# v13 memory (Nov 15): 1.25 GB guest, ~760 MB of it app/system heaps -> the page cache (code of the apps being
# launched) was squeezed to ~280 MB and every launch re-read + LZ4-decompressed ~230 MB of system files.
# zram (kernel v13 has it): idle heaps are compressed in RAM instead, as on every Android phone; Android's
# own values for zram (swappiness 100, page-cluster 0). Plus four packages nothing here needs.
$A shell 'if [ -e /sys/block/zram0 ]; then IFS=: read ma mi < /sys/block/zram0/dev; mkdir -p /dev/block; \
  [ -e /dev/block/zram0 ] || mknod -m 600 /dev/block/zram0 b $ma $mi; echo lz4 > /sys/block/zram0/comp_algorithm; \
  echo 768M > /sys/block/zram0/disksize; mkswap /dev/block/zram0 >/dev/null && swapon /dev/block/zram0; \
  echo 100 > /proc/sys/vm/swappiness; echo 0 > /proc/sys/vm/page-cluster; fi; grep zram /proc/swaps'
$A shell "for p in com.android.dynsystem com.android.onetimeinitializer com.android.statementservice com.android.smspush; do \
  pm disable-user --user 0 \$p >/dev/null 2>&1; done"
# Developer options on in the image (v15+; the app also sets it over adb on every start)
$A shell "settings put global development_settings_enabled 1"
$A shell "settings put secure immersive_mode_confirmations confirmed; settings put global stay_on_while_plugged_in 7; \
  settings put system screen_off_timeout 2147483647; locksettings set-disabled true; settings put global hide_error_dialogs 1; \
  settings put global window_animation_scale 0.5; settings put global transition_animation_scale 0.5; \
  settings put global animator_duration_scale 0.5; pm disable-user com.android.traceur >/dev/null 2>&1; \
  pm disable-user com.android.printspooler >/dev/null 2>&1; setprop ctl.stop vendor.bluetooth-1-1; \
  setprop dalvik.vm.dex2oat64.enabled true; \
  pm disable com.android.keychain; dumpsys battery set ac 1; dumpsys battery set level 100; \
  device_config put interaction_jank_monitor enabled false; \
  device_config put interaction_jank_monitor trace_threshold_missed_frames 1000000; \
  device_config put interaction_jank_monitor trace_threshold_frame_time_millis 1000000; \
  cmd overlay enable-exclusive --category com.android.internal.systemui.navbar.threebutton"
# Responsiveness (Nov 14, v12):
# - the jank monitor (SystemUI, Launcher3, Settings) forks /system/bin/trigger_perfetto whenever a frame misses its
#   deadline - every frame does here: 21% of the profiled CPU during a Settings drag.
# - 3-button navigation: with gestures, SystemUI's edge-back and Launcher3's swipe-up input monitors woke up for
#   EVERY finger move in every app (two more processes per touch event); the iPad's own bottom-edge home gesture
#   also fights Android's swipe-up. Back / Home / Recents are buttons now.
# (Not done: disabling the Bluetooth app - `pm disable com.android.bluetooth` restarts system_server and
#  made every app launch 2x slower in the snapshot, Nov 14.)
# (KeyChain crashes here: no AndroidKeyStore provider -> SystemUI's SysUiBg waited on its bind forever
#  and every quick-settings tile stayed blank. Disabled, the bind fails at once. Battery: the VM has none,
#  healthd says 0% -> Lawnchair's At a Glance showed "Battery low".)
for p in app.lawnchair com.android.systemui com.android.settings com.android.contacts com.android.deskclock \
         com.android.gallery3d com.android.documentsui com.android.calendar com.bootbox.web; do
  $A shell "cmd package compile -m speed -f $p" | tail -1
done
# compiled code takes effect in new processes: restart the apps, then open each once (warm caches)
# SystemUI is KILLED, not force-stopped: a force-stop of the wallpaper's package makes WallpaperManagerService
# clear the wallpaper (v8 first take came up on the AOSP default). The original wallpaper is re-installed first.
adb -s 127.0.0.1:6555 push /tmp/wall.jpg /data/local/tmp/wall.jpg >/dev/null
$A shell "settings put secure sysui_qs_tiles internet,bt,flashlight,dnd,alarm,airplane,controls,wallet,rotation,battery,cast,screenrecord,mictoggle,cameratoggle; \
  for f in wallpaper wallpaper_orig; do cp /data/local/tmp/wall.jpg /data/system/users/0/\$f; chown system:system /data/system/users/0/\$f; chmod 600 /data/system/users/0/\$f; done; \
  pkill -f com.android.systemui" ; sleep 25
# the launcher restarts only once the system bars are back: started while SystemUI was down it measured the
# screen without them and kept that layout (v15 first takes: the home icons sat 22 px high, labels cut off)
$A shell "am force-stop app.lawnchair; input keyevent KEYCODE_HOME"; sleep 20
for c in com.android.settings/.Settings com.android.deskclock/.DeskClock com.android.contacts/.activities.PeopleActivity \
         com.android.documentsui/.LauncherActivity com.android.calendar/.AllInOneActivity; do
  $A shell "am start -W -n $c" | grep -E "TotalTime"; sleep 3; $A shell "input keyevent KEYCODE_HOME"; sleep 3
done
# the browser (web/, v15): started once so the WebView code and its GPU programs are warm in the snapshot, then closed
$A shell "am start -W -n com.bootbox.web/.Web" | grep -E "TotalTime"; sleep 25
$A shell "input keyevent KEYCODE_BACK"; sleep 4; $A shell "input keyevent KEYCODE_HOME"; sleep 3
# Lawnchair At a Glance: date only (the VM has no battery; Now Playing needs notification dots).
# The taps flip two switches, so they must run once per user-data disk: GLANCE_DONE=1 skips them when the
# disk comes from an earlier image (v15 started from v14's and flipped them back on the first take).
if [ -z "$GLANCE_DONE" ]; then
$A shell "cmd notification allow_listener app.lawnchair/com.android.launcher3.notification.NotificationListener; am start -n app.lawnchair/.ui.preferences.PreferenceActivity >/dev/null"
sleep 10; $A shell "input tap 160 222"; sleep 6; $A shell "input tap 352 328"; sleep 3
$A shell "input tap 754 461"; sleep 3; $A shell "input tap 754 506"; sleep 3
fi
$A shell "service call SurfaceFlinger 1008 i32 1 >/dev/null; input keyevent KEYCODE_HOME"
sleep 20
# finish the background compilation now (otherwise dex2oat runs "post-boot" right after every resume)
$A shell "cmd package bg-dexopt-job" | tail -1
# warm the everyday UI paths (their Skia programs and caches go into the snapshot): app drawer, shade, recents
for i in 1 2; do
  $A shell "input swipe 400 450 400 120 250"; sleep 8; $A shell "input swipe 400 150 400 560 250"; sleep 8
  $A shell "input swipe 400 2 400 400 250"; sleep 8; $A shell "cmd statusbar expand-settings"; sleep 8
  $A shell "input swipe 400 500 400 50 250"; sleep 6
  $A shell "input keyevent KEYCODE_APP_SWITCH"; sleep 10; $A shell "input keyevent KEYCODE_HOME"; sleep 8
done
$A shell "cmd statusbar collapse; input keyevent KEYCODE_HOME; stop llkd-0; stop llkd-1"
# the VNC bridge (keys; touch fallback when the engine has no direct touch) must not queue behind app work
$A shell 'for p in $(pidof vncserver); do renice -n -10 -p $p; for t in /proc/$p/task/*; do renice -n -10 -p ${t##*/}; done; done' >/dev/null 2>&1
sleep 10
# v14: the home screen must really be on screen. v13 was captured with the launcher's window hidden (the
# recents warm-up above raced the last HOME) and resumed to a black screen with only the bars - unusable.
# A screenshot of the real home is ~130 KB as PNG, an empty one ~6 KB.
for i in 1 2 3 4; do
  n=$($A exec-out screencap -p 2>/dev/null | wc -c)
  [ "$n" -gt 60000 ] && break
  $A shell "am force-stop com.android.launcher3; am force-stop app.lawnchair; input keyevent KEYCODE_HOME"; sleep 30
done
echo "home screenshot bytes: $n"
echo "composition: $($A shell dumpsys SurfaceFlinger | grep -o 'usesClientComposition=[a-z]*' | head -1)"
echo "wallpaper: $($A shell ls -la /data/system/users/0/wallpaper 2>&1 | cut -c1-60)"
