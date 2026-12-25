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
adb push takeout-test.zip /sdcard/Download/; adb shell am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d file:///sdcard/Download/takeout-test.zip; sleep 3
adb shell am start -n $P/.MainActivity; sleep 3
tap 1018 965 2; tap 945 2205 2; shot a0-settings
tap 400 681 6; shot a-picker
touch_text takeout-test 8; shot b-imported; cp u.xml shots/
tap 405 2205 15; shot c-newvideos
tap 500 368 4; shot d-channels
