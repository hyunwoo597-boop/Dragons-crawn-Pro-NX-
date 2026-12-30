# Voice Clone AI 0.6.2 (시험판)

짧은 녹음에서 음색을 복제해, 그 목소리로 한국어를 말하게 하는 안드로이드 앱. 모든 처리는 휴대폰 안에서 한다.

## 기능
- 목소리 만들기: 마이크 녹음 또는 소리 파일(WAV, MP3, M4A 등), 구간 자르기, 녹음 상태 경고
- 좋은 5~9초 구간 자동 선택, 자동 받아쓰기(Whisper small, 폰 안에서 처리)
- 일괄 더빙: 영어를 자동으로 받아쓰고 한국어로 번역해 대본을 채움(폰 안에서 처리, 모델 1.4GB는 따로 설치)
- 말하기: 한국어 문장을 복제한 목소리로 만들기, 원본과 비교해 듣기, WAV 저장, 게임 원본 규격에 맞춰 저장
- 일괄 더빙: 음성 ZIP과 대본으로 한꺼번에 만들기. 파일명, 폴더, 샘플레이트, 비트, 채널, 샘플 수 유지. 중단 뒤 이어하기
- 페르시아의 왕자 2 압축 음성(NIS_*, DIG_* 일부) 자동 복원
- 여러 구간과 여러 번의 결과를 비교해 가장 닮은 것을 고름. 뭉개진 발음은 받아쓰기로 걸러 냄. NeuTTS 엔진에는 목소리를 따르는 세기를 정하는 함수 하나를 더했다(`tools/neutts_voice_strength.patch`)
- 고품질 모델(선택): Qwen3-TTS 0.6B를 폰 안에서 돌림. 빠른 모델보다 느리지만, 공개 음성 시험(LibriSpeech 6명, 11kHz로 낮춘 영어 → 한국어, 원본 약 20초, 6번 중 선택)에서 WeSpeaker 평균 0.77, 문장의 94%가 0.70 이상
- 페르시아의 왕자 2: ZIP에 NISDIGI.DAT가 있으면 더빙한 NIS_번호.wav를 게임 압축 형식으로 다시 넣어 준다
- 만든 음성마다 원본과 닮은 정도를 별도 모델(WeSpeaker)로 측정. 0.55 이상이면 많이 닮음, 0.40 미만이면 다른 목소리에 가까움(게임 대사 47개로 정한 경험칙)
- 인터넷 권한 없음, 엔진의 사용량 보고 기능 제외

## 아직 없는 것
- 일본어 음성 받아쓰기와 번역
- 일본어 녹음으로 목소리 만들기(107MB 사전이 따로 필요)
- 화면을 끈 상태에서의 일괄 작업

## 빌드
`voice-clone-ai` 브랜치에 올리면 GitHub Actions가 엔진과 APK를 빌드한다(Actions 결과의 VoiceCloneAI-0.6.2).
직접 하려면 `ANDROID_NDK=... ANDROID_HOME=... tools/fetch_engine.sh` 다음 `gradle assembleDebug`.
핵심 코드 시험은 `coretest/CoreTest.java`.

## 모델
NeuTTS Mini 1 파일 3개는 사용자가 허깅페이스에서 조건에 동의하고 받아 앱에 넣는다. 저장소와 APK에는 들어 있지 않다.

## 라이선스
- 엔진과 모델: NeuTTS Open License 1.1. 연 매출 100만 달러 미만일 때만 상업 이용 가능. 배포할 때 라이선스 사본을 함께 준다(앱의 설정 > 오픈소스 라이선스).
- 음성 인코더 모델: Apache 2.0. 유사도 모델 WeSpeaker: Apache 2.0. ONNX Runtime: MIT. Whisper 모델과 whisper.cpp: MIT. 번역 모델 Midm 2.0 Mini(KT)와 llama.cpp: MIT. Qwen3-TTS 모델: Apache 2.0, qwentts.cpp: MIT. 그 밖의 구성 요소는 THIRD_PARTY_NOTICES.md 참고.
- 목소리 주인의 허락은 별도로 필요하다. 게임 원본 음성을 판매용 앱이나 홍보물에 넣지 말 것.
