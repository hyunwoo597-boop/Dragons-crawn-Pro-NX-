#!/usr/bin/env bash
# 가상 기기에 한국어 음성 앱을 깔고, 폰 목소리로 해설 5줄 만들기와 만든 파일 가져와 나누기를 화면에서 해 본다.
set -uo pipefail
ADB=$(type -P adb)
adb() { timeout 90 "$ADB" "$@"; }
P=kr.voicecloneai.test
crash() { adb logcat -d -b crash,main,system | grep -E 'VCA_|AndroidRuntime|FATAL|ANR in|TextToSpeech|espeak' | cut -c1-250 | tail -60; }
shot() { adb exec-out screencap -p > "$1.png"; convert "$1.png" -resize 360x -quality 60 "$1.jpg"; echo "SHOT_BEGIN $1"; base64 -w 0 "$1.jpg"; echo; echo "SHOT_END $1"; }
find_text() { adb shell uiautomator dump /sdcard/ui.xml > /dev/null 2>&1; adb shell cat /sdcard/ui.xml | python3 -c "
import re,sys
m=[x for x in re.findall(r'text=\"([^\"]*)\"[^>]*bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\"',sys.stdin.read()) if sys.argv[1] in x[0]]
if m: x=m[0]; print((int(x[1])+int(x[3]))//2,(int(x[2])+int(x[4]))//2)" "$1"; }
hunt() { local at; for _ in 1 2 3 4 5; do at=$(find_text "$1"); [ -n "$at" ] && { echo $at; return 0; }; adb shell input swipe $((W / 2)) $((H * 6 / 10)) $((W / 2)) $((H * 4 / 10)) 300 < /dev/null; sleep 2; done; return 1; }
wait_log() { for _ in $(seq 1 "$2"); do sleep 3; adb logcat -d -s VCA_SELFTEST | grep -qE "$1_OK|$1_BAD" && break; done; adb logcat -d -s VCA_SELFTEST VCA_PHONE | tail -25; adb logcat -d -s VCA_SELFTEST | grep -q "$1_OK" || { crash; exit 1; }; adb logcat -c; }
adb install -r "$1" || exit 1
adb install -r "$2" || exit 1
read -r W H < <(adb shell wm size | tail -1 | sed 's/.*: //' | tr 'x' ' ' | tr -d '\r')
adb root; sleep 5; adb wait-for-device
adb shell am start -n com.reecedunn.espeak/.DownloadVoiceData; sleep 20   # 앱에 든 음성 자료를 푼다
adb shell monkey -p com.reecedunn.espeak -c android.intent.category.LAUNCHER 1 > /dev/null; sleep 5; shot espeak
adb logcat -c
adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 5
adb shell run-as $P sh -c "'mkdir -p files/model; for f in backbone decoder voice-encoder; do echo x > files/model/neutts-\$f-q8_0.gguf; done'"
adb shell input keyevent HOME; sleep 2
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez phone true; wait_log GAME 60
adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 4; shot phone_page
at=$(hunt '처음 5줄만') || { echo "5줄 단추를 찾지 못함"; shot phone_bad; exit 1; }
adb shell input tap $at; ok=
for _ in $(seq 1 30); do sleep 2; ok=$(find_text '다 만들었습니다'); [ -n "$ok" ] && break; done
shot phone_done; [ -n "$ok" ] || { echo "폰 목소리로 만들지 못함"; crash; exit 1; }
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez pack true; wait_log PACK 60
adb shell input keyevent HOME; sleep 2
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez bring true; wait_log BRING 30
adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; ok=
for _ in $(seq 1 20); do sleep 2; ok=$(find_text '5줄을 넣었습니다'); [ -n "$ok" ] && break; done
shot brought; [ -n "$ok" ] || { echo "가져온 파일을 넣지 못함"; crash; exit 1; }
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez pack true; wait_log PACK 60
# 타입캐스트
tap() { local at; at=$(hunt "$1") || { echo "‘$1’ 단추를 찾지 못함"; shot tap_bad; crash; exit 1; }; adb shell input tap $at; sleep "${2:-2}"; }
adb shell input keyevent HOME; sleep 2
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ei cloud 15000; wait_log CLOUD 30
adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 4
[ -n "$(find_text '일괄 더빙으로')" ] && { adb shell input keyevent BACK; sleep 2; }
shot cloud_page; tap '목소리 고르기' 3; tap '여자 목소리' 2; shot cloud_voices; tap '이야기꾼' 4; shot cloud_pick; tap '이 목소리로' 2
[ -n "$(find_text '이 목소리로')" ] && { at=$(adb shell cat /sdcard/ui.xml | python3 -c "
import re,sys
for x in re.findall(r'text=\"([^\"]*)\"[^>]*bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\"',sys.stdin.read()):
    if x[0]=='이 목소리로': print((int(x[1])+int(x[3]))//2,(int(x[2])+int(x[4]))//2)"); adb shell input tap $at; sleep 2; }
tap '처음 5줄만' 3; shot cloud_ask
at=$(adb shell uiautomator dump /sdcard/ui.xml > /dev/null 2>&1; adb shell cat /sdcard/ui.xml | python3 -c "
import re,sys
for x in re.findall(r'text=\"([^\"]*)\"[^>]*bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\"',sys.stdin.read()):
    if x[0]=='만들기': print((int(x[1])+int(x[3]))//2,(int(x[2])+int(x[4]))//2)"); [ -n "$at" ] || { echo "만들기 단추를 찾지 못함"; exit 1; }
adb shell input tap $at; ok=
for _ in $(seq 1 20); do sleep 2; ok=$(find_text '다 만들었습니다'); [ -n "$ok" ] && break; done
adb shell input swipe $((W / 2)) $((H * 3 / 10)) $((W / 2)) $((H * 6 / 10)) 300; sleep 1; shot cloud_done; adb logcat -d -s VCA_SELFTEST | grep 'cloud 보냄'
[ -n "$ok" ] || { echo "타입캐스트로 만들지 못함"; crash; exit 1; }
[ "$(adb logcat -d -s VCA_SELFTEST | grep -c 'cloud 보냄')" = 2 ] || { echo "같은 대사를 여러 번 보냄"; exit 1; }
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez pack true; wait_log PACK 60
# 크레딧이 모자라면 추가 요금 없이 멈춰야 한다
adb shell input keyevent HOME; sleep 2
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ei cloud 20; wait_log CLOUD 30
adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 4
tap '전체 만들기' 3; shot cloud_low
at=$(adb shell uiautomator dump /sdcard/ui.xml > /dev/null 2>&1; adb shell cat /sdcard/ui.xml | python3 -c "
import re,sys
for x in re.findall(r'text=\"([^\"]*)\"[^>]*bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\"',sys.stdin.read()):
    if x[0]=='만들기': print((int(x[1])+int(x[3]))//2,(int(x[2])+int(x[4]))//2)"); adb shell input tap $at; ok=
for _ in $(seq 1 15); do sleep 2; ok=$(find_text '크레딧을 거의 다 썼습니다'); [ -n "$ok" ] && break; done
shot cloud_stop; [ -n "$ok" ] || { echo "크레딧이 모자라도 멈추지 않음"; crash; exit 1; }
echo 폰 목소리와 타입캐스트 시험 통과
