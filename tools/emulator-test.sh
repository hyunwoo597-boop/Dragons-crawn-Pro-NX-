#!/bin/bash
# 에뮬레이터에서 실행·구독 가져오기·배포 APK 설치를 확인하고 화면을 남긴다.
P=com.luka.fourthtube; mkdir -p shots
shot() { adb exec-out screencap -p > shots/$1.png; }
send() { adb shell "am start -n $P/.MainActivity -a android.intent.action.SEND -t text/plain --es android.intent.extra.TEXT '$1'"; }
tap() { adb shell input tap $1 $2; sleep ${3:-4}; }
adb install test.apk || exit 1
adb logcat -c
adb shell am start -W -n $P/.MainActivity; sleep 12; shot 1-home
adb logcat -d | grep -E "chromium|AndroidRuntime|fourthtube" | tail -200 > shots/log.txt
adb shell pidof $P || { echo "앱이 죽었음"; exit 1; }
! grep -q "FATAL EXCEPTION" shots/log.txt
# 정식 서명 APK: 검증 후 1.0 위에 덮어 설치
"$(ls -d $ANDROID_HOME/build-tools/* | sort -V | tail -1)/apksigner" verify -v release/FourthTube-Android-1.1.apk > shots/verify.txt 2>&1 || exit 1
adb uninstall $P; adb install release/old-1.0.apk && adb install -r release/FourthTube-Android-1.1.apk >> shots/verify.txt || exit 1
adb shell dumpsys package $P | grep versionName >> shots/verify.txt
# 구독 파일 가져오기: ZIP을 만들어 파일 선택창에서 직접 고른다
touch_text() { # 화면에서 글자를 찾아 누름
  adb shell uiautomator dump /sdcard/u.xml >/dev/null; adb exec-out cat /sdcard/u.xml > u.xml
  xy=$(python3 - "$1" <<'P'
import re,sys
import xml.etree.ElementTree as E
for n in E.parse('u.xml').iter('node'):
    if sys.argv[1] in n.get('text','')+n.get('content-desc',''):
        a,b,c,d=map(int,re.findall(r'\d+',n.get('bounds'))); print((a+c)//2,(b+d)//2); break
P
); echo "$1 -> $xy" >> shots/touch.txt; [ -n "$xy" ] && adb shell input tap $xy; sleep ${2:-4}; }
mkdir -p "z/Takeout/YouTube 및 YouTube Music/구독정보"
printf '채널 ID,채널 URL,채널 제목\nUC4QobU6STFB0P71PMvOGN5A,http://www.youtube.com/channel/UC4QobU6STFB0P71PMvOGN5A,jawed\nUC_x5XG1OV2P6uZZ5FSM9Ttw,http://www.youtube.com/channel/UC_x5XG1OV2P6uZZ5FSM9Ttw,"Google, Developers"\nUCLA_DiR1FfKNvjuUpBHmylQ,http://www.youtube.com/channel/UCLA_DiR1FfKNvjuUpBHmylQ,NASA\n' > "z/Takeout/YouTube 및 YouTube Music/구독정보/구독정보.csv"
python3 -c "import shutil;shutil.make_archive('takeout-test','zip','z')"
adb logcat -c; adb push takeout-test.zip /sdcard/Download/; adb shell am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d file:///sdcard/Download/takeout-test.zip; sleep 3
adb shell am start -n $P/.MainActivity; sleep 3
tap 945 2205 2; shot a0-settings
tap 400 681 6; shot a-picker
sleep 5; echo "before $(adb shell pidof $P)" >> shots/touch.txt; adb shell am kill $P; sleep 3; echo "after kill [$(adb shell pidof $P)]" >> shots/touch.txt; touch_text takeout-test 12; shot b-imported; cp u.xml shots/
tap 405 2205 15; shot c-newvideos
tap 360 368 4; shot d-channels
adb shell pidof $P >> shots/verify.txt
adb logcat -d -b crash > shots/crash.txt
adb logcat -d | grep -E "am_proc|Killing|Process.*died|Force|fourthtube.*(kill|died|Displayed|START)|lowmemory|AndroidRuntime" | tail -60 > shots/life.txt
