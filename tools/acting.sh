#!/usr/bin/env bash
# 가상 기기에서 감정 연기 모델을 진짜로 돌려 본다. 화면은 로그에 base64로 남긴다.
set -uo pipefail
ADB=$(type -P adb)
adb() { timeout 90 "$ADB" "$@"; }
P=kr.voicecloneai.test
crash() { adb logcat -d -b crash,main,system | grep -E 'VCA_|AndroidRuntime|FATAL|ANR in|lowmemorykiller|DEBUG  *:' | cut -c1-250 | tail -60; }
shot() { adb exec-out screencap -p > "$1.png"; convert "$1.png" -resize 360x -quality 60 "$1.jpg"; echo "SHOT_BEGIN $1"; base64 -w 0 "$1.jpg"; echo; echo "SHOT_END $1"; }
find_text() { adb shell uiautomator dump /sdcard/ui.xml > /dev/null 2>&1; adb shell cat /sdcard/ui.xml | python3 -c "
import re,sys
m=[x for x in re.findall(r'text=\"([^\"]*)\"[^>]*bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\"',sys.stdin.read()) if sys.argv[1] in x[0]]
if m: x=m[0]; print((int(x[1])+int(x[3]))//2,(int(x[2])+int(x[4]))//2)" "$1"; }
hunt() { local at; for _ in 1 2 3 4 5; do at=$(find_text "$1"); [ -n "$at" ] && { echo $at; return 0; }; adb shell input swipe $((W / 2)) $((H * 6 / 10)) $((W / 2)) $((H * 4 / 10)) 300 < /dev/null; sleep 2; done; return 1; }
tap() { local at; at=$(hunt "$1") || { echo "‘$1’ 단추를 찾지 못함"; shot tap_bad; crash; exit 1; }; adb shell input tap $at; sleep "${2:-2}"; }
wait_log() { for _ in $(seq 1 "$2"); do sleep 3; adb logcat -d -s VCA_SELFTEST | grep -qE "$1_OK|$1_BAD" && break; done; adb logcat -d -s VCA_SELFTEST | tail -25; adb logcat -d -s VCA_SELFTEST | grep -q "$1_OK" || { crash; exit 1; }; adb logcat -c; }
adb install -r "$1" || exit 1
read -r W H < <(adb shell wm size | tail -1 | sed 's/.*: //' | tr 'x' ' ' | tr -d '\r')
adb logcat -c
adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 5
adb shell run-as $P sh -c "'mkdir -p files/model; for f in backbone decoder voice-encoder; do echo x > files/model/neutts-\$f-q8_0.gguf; done'"
for f in CosyVoice3-2512_Q8_0.gguf speech_tokenizer_v3.int8.onnx campplus.onnx; do
    timeout 600 "$ADB" push $f /data/local/tmp/cv.bin | tail -1
    timeout 300 "$ADB" shell "cat /data/local/tmp/cv.bin | run-as $P sh -c 'cat > files/model/$f'"
    adb shell rm /data/local/tmp/cv.bin
done
adb shell input keyevent HOME; sleep 2
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez act true; wait_log ACT 300
adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 4; tap '말하기' 3; shot act_speak; tap '자동 (대사를' 2; shot act_moods; adb shell input keyevent BACK; sleep 1
adb shell input keyevent HOME; sleep 2
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez game true; wait_log GAME 100
adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 4; shot act_page
tap '강하게' 2
at=$(hunt '처음 5줄만') || { echo "5줄 단추를 찾지 못함"; shot act_bad; exit 1; }
shot act_ready; adb shell input tap $at; ok=
for _ in $(seq 1 200); do sleep 3; ok=$(find_text '다 만들었습니다'); [ -n "$ok" ] && break; done
shot act_done; [ -n "$ok" ] || { echo "감정 연기로 만들지 못함"; crash; exit 1; }
adb shell input swipe $((W / 2)) $((H * 3 / 10)) $((W / 2)) $((H * 9 / 10)) 200; sleep 1; adb shell input swipe $((W / 2)) $((H * 3 / 10)) $((W / 2)) $((H * 9 / 10)) 200; sleep 1
tap '대사 보고 고치기' 3; shot act_lines
tap '감정: ' 2; shot act_line_moods; tap '분노' 2; shot act_line_level; tap '강하게' 2; ok=
for _ in $(seq 1 60); do sleep 3; ok=$(find_text '새로 만들었습니다'); [ -n "$ok" ] && break; done
shot act_line_done; [ -n "$ok" ] || { echo "한 줄의 감정을 바꾸지 못함"; crash; exit 1; }
[ -n "$(find_text '감정: 분노 강하게')" ] || { echo "고른 감정이 화면에 안 보임"; exit 1; }
adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez pack true; wait_log PACK 60
echo 감정 연기 시험 통과
