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
C='"context":{"client":{"hl":"ko","gl":"KR","clientName":"MWEB","clientVersion":"2.20261201.01.00"}}'
curl -s -H 'Content-Type: application/json' -d "{\"videoId\":\"jNQXAC9IVRw\",$C}" 'https://m.youtube.com/youtubei/v1/next?prettyPrint=false' > shots/next.json
curl -s -H 'Content-Type: application/json' -d "{\"browseId\":\"UC4QobU6STFB0P71PMvOGN5A\",\"params\":\"EgZ2aWRlb3PyBgQKAjoA\",$C}" 'https://m.youtube.com/youtubei/v1/browse?prettyPrint=false' > shots/chan.json
curl -s 'https://www.youtube.com/feeds/videos.xml?channel_id=UC4QobU6STFB0P71PMvOGN5A' > shots/rss.xml
adb shell settings put system accelerometer_rotation 0
adb shell settings put system user_rotation 1; sleep 5; shot 4-land
adb shell settings put system user_rotation 0; sleep 4
adb shell input keyevent KEYCODE_HOME; sleep 5; shot 5-pip
adb shell am start -n $P/.MainActivity; sleep 5; shot 6-return
adb shell input keyevent KEYCODE_BACK; sleep 3; shot 7-back
adb logcat -d | grep -E "chromium|AndroidRuntime|fourthtube" | tail -200 > shots/log.txt
adb shell pidof $P || { echo "앱이 죽었음"; exit 1; }
! grep -q "FATAL EXCEPTION" shots/log.txt
