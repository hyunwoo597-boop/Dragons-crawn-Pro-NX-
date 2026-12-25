#!/bin/bash
# 에뮬레이터에서 실제 유튜브로 검색·재생·전체화면·PIP를 눌러 보고 화면을 남긴다.
P=com.luka.fourthtube; mkdir -p shots
shot() { adb exec-out screencap -p > shots/$1.png; }
send() { adb shell "am start -n $P/.MainActivity -a android.intent.action.SEND -t text/plain --es android.intent.extra.TEXT '$1'"; }
adb install test.apk || exit 1
adb logcat -c
adb shell am start -W -n $P/.MainActivity; sleep 12; shot 1-home
send 'nintendo'; sleep 10; shot 2-search
send 'https://youtu.be/M7lc1UVf-VE'; sleep 20; shot 3a-play
send 'https://youtu.be/aqz-KE-bpKQ'; sleep 15; shot 3b-play
send 'https://youtu.be/jNQXAC9IVRw'; sleep 15; shot 3-play
tap() { adb shell input tap $1 $2; sleep ${3:-4}; }
tap 960 1435 2; tap 378 1602 6; shot 3c-comments
tap 405 2205 9; shot 3d-subs
adb shell settings put system accelerometer_rotation 0
adb shell settings put system user_rotation 1; sleep 5; shot 4-land
adb shell settings put system user_rotation 0; sleep 4
adb shell input keyevent KEYCODE_HOME; sleep 5; shot 5-pip
adb shell am start -n $P/.MainActivity; sleep 5; shot 6-return
adb shell input keyevent KEYCODE_BACK; sleep 3; shot 7-back
tap 405 2205 6; tap 480 960 3; shot 8-subch
adb logcat -d | grep -E "chromium|AndroidRuntime|fourthtube" | tail -200 > shots/log.txt
adb shell pidof $P || { echo "앱이 죽었음"; exit 1; }
! grep -q "FATAL EXCEPTION" shots/log.txt
# 정식 서명된 배포 APK 검증·설치·실행
set -e
"$(ls -d $ANDROID_HOME/build-tools/* | sort -V | tail -1)/apksigner" verify -v --print-certs release/FourthTube-Android-1.0.apk > shots/verify.txt 2>&1
adb uninstall $P; adb install release/FourthTube-Android-1.0.apk >> shots/verify.txt
adb shell am start -W -n $P/.MainActivity; sleep 8; shot 9-release; adb shell pidof $P >> shots/verify.txt
