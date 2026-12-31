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
crash() { adb logcat -d -b crash,main,system | grep -E 'VCA_|AndroidRuntime|FATAL|DEBUG  *:|F libc|ANR in' | grep -vE 'libart.so|base.vdex|core-oj' | cut -c1-300 | tail -75; }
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
for _ in $(seq 1 150); do sleep 2; adb logcat -d -s VCA_SELFTEST | grep -qE 'PASS|FAIL' && break; done
adb logcat -d -s VCA_SELFTEST
adb logcat -d | grep -E 'FATAL|AndroidRuntime|ANR in' | head -30
adb shell pidof $P || { echo "앱이 꺼짐"; exit 1; }
adb logcat -d -s VCA_SELFTEST | grep -q PASS || exit 1
# 화면 시험: 모델이 설치된 것처럼 빈 파일을 두고, 긴 소리를 넣어 자동 구간 고르기와 받아쓰기를 본다
adb shell run-as $P sh -c "'mkdir -p files/model; for f in backbone decoder voice-encoder; do echo x > files/model/neutts-\$f-q8_0.gguf; done'"
adb shell input keyevent HOME; sleep 2
adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null
sleep 5; shot busy
ok=0
for _ in $(seq 1 60); do
    sleep 4
    adb shell uiautomator dump /sdcard/ui.xml > /dev/null 2>&1
    adb shell cat /sdcard/ui.xml | grep -qi "what your country can do for you" && { ok=1; break; }
done
shot card
adb shell pidof $P || { echo "앱이 꺼짐"; crash; exit 1; }
[ $ok = 1 ] || { echo "화면에 받아쓴 글이 안 나옴"; adb shell cat /sdcard/ui.xml | grep -o 'text="[^"]*"' | head -40; crash; exit 1; }
# 번역 시험: 진짜 번역 모델을 넣고 ZIP 하나를 끝까지 해 본다
if [ -f mt.gguf ]; then
    timeout 600 "$ADB" push mt.gguf /data/local/tmp/mt.gguf | tail -1
    timeout 300 "$ADB" shell "cat /data/local/tmp/mt.gguf | run-as $P sh -c 'cat > files/model/Midm-2.0-Mini-Instruct-Q4_K_M.gguf'"
    adb shell rm /data/local/tmp/mt.gguf; adb shell run-as $P ls -l files/model
    adb shell input keyevent HOME; sleep 2
    adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez auto true
    for _ in $(seq 1 200); do sleep 3; adb logcat -d -s VCA_SELFTEST | grep -qE 'AUTO_OK|AUTO_BAD' && break; done
    adb logcat -d -s VCA_SELFTEST | grep -E 'auto|AUTO' -A6
    adb logcat -d -s VCA_SELFTEST | grep -q AUTO_OK || { crash; exit 1; }
    adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 4; shot draft
    adb shell input tap $((W / 2)) $((H / 9)); sleep 3; shot batch
    adb shell pidof $P || { echo "앱이 꺼짐"; crash; exit 1; }
fi
# 자연스러운 엔진 시험: 진짜 모델로 목소리를 뽑고 한국어를 말하게 한 뒤, 받아쓰기로 맞는 말인지 확인한다
if [ -f chatterbox-mtl-q8_0.gguf ]; then
    adb shell input keyevent HOME; adb logcat -c
    adb shell run-as $P rm -f files/model/Midm-2.0-Mini-Instruct-Q4_K_M.gguf
    for f in chatterbox-mtl-q8_0.gguf codec-q8_0.gguf; do
        timeout 600 "$ADB" push $f /data/local/tmp/cb.gguf | tail -1
        timeout 300 "$ADB" shell "cat /data/local/tmp/cb.gguf | run-as $P sh -c 'cat > files/model/$f'"
        adb shell rm /data/local/tmp/cb.gguf
    done
    adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez cb true
    for _ in $(seq 1 200); do sleep 3; adb logcat -d -s VCA_SELFTEST | grep -qE 'CB_OK|CB_BAD' && break; done
    adb logcat -d -s VCA_SELFTEST | grep -E 'cb |CB_' -A6
    adb logcat -d -s VCA_SELFTEST | grep -q CB_OK || { crash; exit 1; }
    adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 4
    adb shell input tap $(sed -n 2p taps.txt); sleep 2; shot cb_speak; adb shell input tap $(sed -n 3p taps.txt); sleep 2
    adb shell input swipe $((W / 2)) $((H * 7 / 10)) $((W / 2)) $((H * 3 / 10)) 300; sleep 2; shot cb_batch
    # 드래곤즈 크라운 해설: 지어낸 게임 파일을 풀고, 화면에서 5줄을 만들고, 모드 파일로 묶는다
    adb shell input keyevent HOME; sleep 2
    adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez game true
    for _ in $(seq 1 100); do sleep 3; adb logcat -d -s VCA_SELFTEST | grep -qE 'GAME_OK|GAME_BAD' && break; done
    adb logcat -d -s VCA_SELFTEST | grep -E 'game|GAME_' -A6
    adb logcat -d -s VCA_SELFTEST | grep -q GAME_OK || { crash; exit 1; }
    adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 4; shot game
    find_text() { adb shell uiautomator dump /sdcard/ui.xml > /dev/null 2>&1; adb shell cat /sdcard/ui.xml | python3 -c "
import re,sys
m=[x for x in re.findall(r'text=\"([^\"]*)\"[^>]*bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\"',sys.stdin.read()) if sys.argv[1] in x[0]]
if m: x=m[0]; print((int(x[1])+int(x[3]))//2,(int(x[2])+int(x[4]))//2)" "$1"; }
    for _ in 1 2 3; do at=$(find_text '처음 5줄만'); [ -n "$at" ] && break; adb shell input swipe $((W / 2)) $((H * 7 / 10)) $((W / 2)) $((H * 4 / 10)) 300; sleep 2; done
    [ -n "$at" ] || { echo "5줄 단추를 찾지 못함"; exit 1; }
    adb shell input tap $at; sleep 20; shot game_busy; done5=
    for _ in $(seq 1 120); do sleep 5; done5=$(find_text '다 만들었습니다'); [ -n "$done5" ] && break; done
    adb shell input swipe $((W / 2)) $((H * 7 / 10)) $((W / 2)) $((H * 3 / 10)) 300; sleep 2; shot game_done
    [ -n "$done5" ] || { echo "해설 5줄을 만들지 못함"; crash; exit 1; }
    adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez pack true
    for _ in $(seq 1 60); do sleep 3; adb logcat -d -s VCA_SELFTEST | grep -qE 'PACK_OK|PACK_BAD' && break; done
    adb logcat -d -s VCA_SELFTEST | grep -E 'game|PACK_' -A6 | tail -20
    adb logcat -d -s VCA_SELFTEST | grep -q PACK_OK || { crash; exit 1; }
    # 만든 대사 이어 듣기: 5개를 저절로 끝까지 넘기는지 본다
    at=
    for _ in 1 2 3 4; do at=$(find_text '만든 대사 이어 듣기'); [ -n "$at" ] && break; adb shell input swipe $((W / 2)) $((H * 4 / 10)) $((W / 2)) $((H * 6 / 10)) 300; sleep 2; done
    [ -n "$at" ] || { echo "듣기 단추를 찾지 못함"; exit 1; }
    adb shell input tap $at; sleep 2; shot listen; end=
    for _ in $(seq 1 15); do sleep 2; end=$(find_text '5 / 5'); [ -n "$end" ] && break; done
    [ -n "$end" ] || { echo "이어 듣기가 끝까지 가지 않음"; shot listen_bad; crash; exit 1; }
    sleep 4; shot listen_end; adb shell input keyevent BACK; sleep 2
    at=$(find_text '대사 보고 고치기'); [ -n "$at" ] && adb shell input tap $at; sleep 3; shot game_lines
    at=$(find_text '일괄 더빙으로'); [ -n "$at" ] && adb shell input tap $at; sleep 2
    for w in '폰 목소리' '파일 넣기'; do
        at=
        for _ in 1 2 3 4; do at=$(find_text "$w"); [ -n "$at" ] && break; adb shell input swipe $((W / 2)) $((H * 6 / 10)) $((W / 2)) $((H * 4 / 10)) 300; sleep 2; done
        [ -n "$at" ] || { echo "$w 단추를 찾지 못함"; exit 1; }
        adb shell input tap $at; sleep 2; shot way_$([ "$w" = '폰 목소리' ] && echo phone || echo bring)
    done
    at=$(find_text '다음 5줄 복사'); [ -n "$at" ] && adb shell input tap $at; sleep 2; shot way_copied
    adb shell pidof $P > /dev/null || { crash; exit 1; }
fi
# 고품질 엔진 시험: 위와 같은 방법
if [ -f qwen-talker-0.6b-base-Q8_0.gguf ]; then
    adb shell am force-stop $P; adb logcat -c
    adb shell run-as $P rm -f files/model/chatterbox-mtl-q8_0.gguf files/model/codec-q8_0.gguf
    for f in qwen-talker-0.6b-base-Q8_0.gguf qwen-tokenizer-12hz-Q8_0.gguf; do
        timeout 600 "$ADB" push $f /data/local/tmp/hq.gguf | tail -1
        timeout 300 "$ADB" shell "cat /data/local/tmp/hq.gguf | run-as $P sh -c 'cat > files/model/$f'"
        adb shell rm /data/local/tmp/hq.gguf
    done
    adb shell am broadcast -n $P/kr.voicecloneai.SelfTest --ez hq true
    for _ in $(seq 1 300); do sleep 3; adb logcat -d -s VCA_SELFTEST | grep -qE 'HQ_OK|HQ_BAD' && break; done
    adb logcat -d -s VCA_SELFTEST | grep -E 'hq |HQ_' -A6
    adb logcat -d -s VCA_SELFTEST | grep -q HQ_OK || { crash; exit 1; }
    adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 4; shot hq
fi
echo "x86_64 시험 통과"
# 참고용: 휴대폰용 ARM APK를 가상 기기의 변환기로 켜 본다. 변환기 문제일 수 있어 실패해도 넘어간다.
if [ -n "${2:-}" ]; then
    adb uninstall $P > /dev/null; adb logcat -c; adb install -r "$2"
    adb shell am start -W -n $P/kr.voicecloneai.MainActivity > /dev/null; sleep 6
    echo "ARM 불러오기 기록:"; adb logcat -d -s VCA_LOAD | tail -5
    adb shell pidof $P && echo "ARM 변환 실행 됨" || echo "ARM 변환 실행 안 됨"
fi
exit 0
