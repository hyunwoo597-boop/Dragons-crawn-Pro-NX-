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
sleep 5; touch_text takeout-test 12; shot b-imported; cp u.xml shots/
tap 405 2205 15; shot c-newvideos
for i in $(seq 30); do adb shell input swipe 540 1900 540 300 80; sleep 0.6; done; sleep 3; shot c2-older
for i in $(seq 30); do adb shell input swipe 540 1900 540 300 80; sleep 0.6; done; sleep 3; shot c3-older
tap 405 2205 8; tap 360 368 4; shot d-channels
adb shell pidof $P >> shots/verify.txt
adb logcat -d -b crash > shots/crash.txt
adb logcat -d | grep -E "am_proc|Killing|Process.*died|Force|fourthtube.*(kill|died|Displayed|START)|lowmemory|AndroidRuntime" | tail -60 > shots/life.txt
C='"context":{"client":{"hl":"ko","gl":"KR","clientName":"MWEB","clientVersion":"2.20261201.01.00","utcOffsetMinutes":540}}'
B='https://m.youtube.com/youtubei/v1/browse?prettyPrint=false'
curl -s -H 'Content-Type: application/json' -d "{\"browseId\":\"UCLA_DiR1FfKNvjuUpBHmylQ\",\"params\":\"EgZ2aWRlb3PyBgQKAjoA\",$C}" "$B" > shots/chan.json
python3 - <<'P' > toks.txt
import json
def w(o,p=''):
    if isinstance(o,dict):
        for k,v in o.items():
            if k=='continuationCommand' or k in('nextContinuationData','reloadContinuationData'): print((v.get('token') or v.get('continuation') or ''),p+'/'+k)
            w(v,p+'/'+k)
    elif isinstance(o,list):
        for i,v in enumerate(o): w(v,p+'/'+str(i))
w(json.load(open('shots/chan.json')))
P
cp toks.txt shots/; n=0; while read -r T path; do n=$((n+1)); curl -s -H 'Content-Type: application/json' -d "{\"continuation\":\"$T\",$C}" "$B" > shots/cont$n.json; done < <(tail -3 toks.txt)
