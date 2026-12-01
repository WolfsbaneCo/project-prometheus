#!/usr/bin/env bash
# CI's check of the Android app in an emulator (android.yml): installs the APK, then runs the app
# three times and takes a screenshot each time: a GBA test program held sideways, the same held
# upright (the picture at the top, the controls below), and the library upright. Shows what the app
# logged. Arguments: the APK and a .gba test program (public-domain homebrew, never a game).
set -euo pipefail
apk="$1"
rom="$2"
pkg=com.wolfsbane.prometheus
adb install -r "$apk"
sleep 5  # Android rearranges a newly installed app's resources a moment later
adb shell settings put system accelerometer_rotation 0
adb shell input keyevent KEYCODE_WAKEUP
adb shell wm dismiss-keyguard || true
# Handed to the app as the app itself (a file adb puts in the app's folder belongs to adb, and the
# app may not read it), in its private folder.
priv=/data/user/0/$pkg/files
adb shell run-as "$pkg" mkdir -p files
adb exec-in run-as "$pkg" sh -c 'cat > files/test.gba' < "$rom"
adb logcat -c

# One run: the phone turned (1 sideways, 0 upright), the app started with `args` (comma-separated),
# a screenshot taken; the app closes itself once it has it.
run() {
  local name="$1" rotation="$2" args="$3"
  adb shell settings put system user_rotation "$rotation"
  sleep 2
  adb shell run-as "$pkg" rm -f "files/$name.png"
  adb shell am start -W -n "$pkg/.PrometheusActivity" --esa args "$args,--screenshot,$priv/$name.png"
  for _ in $(seq 1 90); do
    sleep 2
    adb shell pidof "$pkg" > /dev/null || break
  done
  echo "---- prometheus.log ($name) ----"
  adb exec-out run-as "$pkg" cat files/prometheus.log || true
  adb exec-out run-as "$pkg" cat "files/$name.png" > "$name.png"
  test -s "$name.png"
}
run game-sideways 1 "$priv/test.gba,--frames,300"
run game-upright 0 "$priv/test.gba,--frames,240"
run library-upright 0 "--frames,90"

echo "---- the app's log (logcat) ----"
adb logcat -d -s SDL SDL/APP Prometheus AndroidRuntime DEBUG libc | tail -400 || true
echo "---- files ----"
adb shell run-as "$pkg" ls -la files || true
# The screenshots, small, in the log (CI's artifacts aren't always reachable from where it is
# looked at).
for name in game-sideways game-upright library-upright; do
  convert "$name.png" -resize 400x400 "$name-small.png"
  echo "---- screenshot $name (PNG, base64) ----"
  base64 -w 0 "$name-small.png"
  echo
  echo "---- end of screenshot ----"
done
