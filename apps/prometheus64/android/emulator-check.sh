#!/usr/bin/env bash
# CI's check of the Android app in an emulator (android.yml): installs the APK, starts a GBA test
# program in it, takes a screenshot of it running and shows what the app logged. Arguments: the APK
# and a .gba test program (public-domain homebrew, never a game).
set -euo pipefail
apk="$1"
rom="$2"
pkg=com.wolfsbane.prometheus
dir=/sdcard/Android/data/$pkg/files
adb install -r "$apk"
sleep 5  # Android rearranges a newly installed app's resources a moment later
# Awake, unlocked and sideways, as a phone is when a game is played.
adb shell settings put system accelerometer_rotation 0
adb shell settings put system user_rotation 1
adb shell input keyevent KEYCODE_WAKEUP
adb shell wm dismiss-keyguard || true
# Handed to the app as the app itself (a file adb puts in the app's folder belongs to adb, and the
# app may not read it), in its private folder.
priv=/data/user/0/$pkg/files
adb shell run-as "$pkg" mkdir -p files
adb exec-in run-as "$pkg" sh -c 'cat > files/test.gba' < "$rom"
adb logcat -c
adb shell am start -W -n "$pkg/.PrometheusActivity" --esa args "$priv/test.gba,--screenshot,$priv/shot.png,--frames,300"
# The app closes itself once the screenshot is taken.
for _ in $(seq 1 90); do
  sleep 2
  adb shell pidof "$pkg" > /dev/null || break
done
echo "---- the app's log (logcat) ----"
adb logcat -d -s SDL SDL/APP Prometheus AndroidRuntime DEBUG libc | tail -300 || true
echo "---- prometheus.log ----"
adb exec-out run-as "$pkg" cat files/prometheus.log || true
echo "---- prometheus-previous.log ----"
adb exec-out run-as "$pkg" cat files/prometheus-previous.log || true
echo "---- files ----"
adb shell run-as "$pkg" ls -la files || true
adb exec-out run-as "$pkg" cat files/shot.png > shot.png
test -s shot.png
# The screenshot, small, in the log (CI's artifacts aren't always reachable from where it is looked at).
convert shot.png -resize 400x shot-small.png
echo "---- screenshot (PNG, base64) ----"
base64 -w 0 shot-small.png
echo
echo "---- end of screenshot ----"
