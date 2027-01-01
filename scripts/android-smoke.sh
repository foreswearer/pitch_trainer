#!/usr/bin/env bash
# Installs the APK on the connected device, plays through both exercises and fails on a crash.
set -euo pipefail
cd "$(dirname "$0")/.."
app=io.github.foreswearer.pitchtrainer
mkdir -p build/screens
shot() { adb exec-out screencap -p > "build/screens/$1.png"; }
# Taps a control by the name screen readers use.
tap() {
    for _ in 1 2 3 4 5; do
        adb shell uiautomator dump /sdcard/ui.xml > /dev/null 2>&1 || true
        adb pull /sdcard/ui.xml build/screens/ui.xml > /dev/null 2>&1 || true
        at=$(python3 - "$1" <<'P'
import re, sys
xml = open('build/screens/ui.xml', encoding='utf-8').read()
for node in re.findall(r'<node [^>]*>', xml):
    name = re.search(r'(?:content-desc|text)="([^"]+)"', node)
    if name and name.group(1) == sys.argv[1]:
        a, b, c, d = map(int, re.search(r'bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', node).groups())
        print((a + c) // 2, (b + d) // 2)
        break
P
)
        [ -n "$at" ] && { adb shell input tap $at; return; }
        sleep 1
    done
    echo "no control named $1" >&2
    return 1
}
finish() { adb logcat -d > build/screens/logcat.txt || true; }
trap finish EXIT

adb shell getprop ro.product.cpu.abilist
adb install -g build/pitch-trainer.apk
adb logcat -c
adb shell am start -W -n $app/.MainActivity
sleep 6
shot 1-start
pid=$(adb shell pidof $app)
tap Start
sleep 3
shot 2-sing
tap Intervals
tap Start
sleep 3
shot 3-interval
tap "Perfect 5th"
sleep 0.5
shot 4-answer
adb shell input keyevent KEYCODE_HOME
sleep 1
adb shell am start -W -n $app/.MainActivity
sleep 2
shot 5-resumed
[ "$(adb shell pidof $app)" = "$pid" ] || { echo "the app crashed" >&2; exit 1; }
