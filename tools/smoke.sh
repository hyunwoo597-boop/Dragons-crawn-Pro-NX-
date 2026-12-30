#!/usr/bin/env bash
# 가상 기기에서 앱을 켜고, 네 화면을 눌러 보고, 자체 시험을 돌린다. 화면은 로그에 base64로 남긴다.
set -uo pipefail
ADB=$(type -P adb)
adb() { timeout 90 "$ADB" "$@"; }
P=kr.voicecloneai.test
adb shell getprop ro.product.cpu.abilist
adb install -r "$1" || exit 1
adb logcat -c
adb shell am start -W -n $P/kr.voicecloneai.MainActivity || exit 1
sleep 8
crash() { adb logcat -d -b crash,main,system | grep -E 'AndroidRuntime|FATAL|DEBUG  *:|libc  *:|linker|kr\.voicecloneai|ANR in' | tail -90; }
adb shell pidof $P || { echo '켜지자마자 꺼짐'; crash; exit 1; }
shot() { adb exec-out screencap -p > "$1.png"; convert "$1.png" -resize 360x -quality 60 "$1.jpg"; echo "SHOT_BEGIN $1"; base64 -w 0 "$1.jpg"; echo; echo "SHOT_END $1"; }
read -r W H < <(adb shell wm size | tail -1 | sed 's/.*: //' | tr 'x' ' ' | tr -d '\r')
shot settings
adb shell uiautomator dump /sdcard/ui.xml > /dev/null
adb shell cat /sdcard/ui.xml | python3 -c "
import re,sys
s=sys.stdin.read()
for t in ('목소리','말하기','일괄 더빙'):
    m=[x for x in re.findall(r'text=\"([^\"]*)\"[^>]*bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\"',s) if x[0]==t]
    if m: x=m[-1]; print((int(x[1])+int(x[3]))//2,(int(x[2])+int(x[4]))//2)" > taps.txt
cat taps.txt
i=0
while read -r x y; do adb shell input tap "$x" "$y" < /dev/null; sleep 2; i=$((i+1)); [ $i = 1 ] && shot voices < /dev/null; done < taps.txt
[ "$i" = 3 ] || { echo "화면 단추를 찾지 못함"; crash; exit 1; }
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest
for _ in $(seq 1 45); do sleep 2; adb logcat -d -s VCA_SELFTEST | grep -qE 'PASS|FAIL' && break; done
adb logcat -d -s VCA_SELFTEST
adb logcat -d | grep -E 'FATAL|AndroidRuntime|ANR in' | head -30
adb shell pidof $P || { echo "앱이 꺼짐"; exit 1; }
adb logcat -d -s VCA_SELFTEST | grep -q PASS
