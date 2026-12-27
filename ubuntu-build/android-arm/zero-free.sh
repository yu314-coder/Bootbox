#!/bin/sh
# zero-free.sh : drop the unmapped page cache and overwrite the guest's free memory with zeros right before the state is
# saved. The engine skips empty pages when it loads the state, so this memory costs the host nothing until Android uses it
# (v16: saved state 1380 -> 922 MB with a 1024 MB guest).
A="adb -s 127.0.0.1:6555"
$A shell 'rm -f /data/local/tmp/*.png /data/local/tmp/*.jpg; sync; echo 3 > /proc/sys/vm/drop_caches
  for i in 1 2; do f=$(awk "/MemFree/{print int(\$2/1024)-24}" /proc/meminfo); dd if=/dev/zero of=/dev/null bs=${f}M count=1 2>/dev/null; done
  grep -E "MemFree|MemAvailable" /proc/meminfo'
