# N64 네이티브 엔진 (스위치)

N64ModernRuntime + GLideN64를 닌텐도 스위치 홈브루로 묶은 실행 엔진입니다. 에뮬레이터가 아니라, 켤 때 사용자의 롬에 있는 게임 코드를 기기 안에서 ARM64 기계어로 바꾸고 N64 시스템 함수는 엔진 함수로 잇습니다.

**게임 코드, 롬, 게임 데이터, 한글 패치는 들어 있지 않으며 이것만으로는 아무것도 실행되지 않습니다.**

- `src/`, `switch/` 모든 게임이 같이 쓰는 엔진
- `games/<이름>/` 게임마다 다른 것: 함수와 점프표의 주소 목록(코드 내용은 없음), 시스템 함수 자리, 설정
- `tools/mktable.py` 분석 결과로 주소 목록을 만드는 도구
- `tests/` 무작위 코드로 하는 변환기 시험 (게임 데이터를 쓰지 않음)

지원하는 게임: 신세기 에반게리온 (NEVJ), 동키콩 64 일본판 (NDOJ), 이상한 던전 풍래의 시렌 2 (NSIJ), 슈퍼로봇대전 64 (NS4J)

## 울트라64NX (`ultra64nx/`)

스위치에서 바로 도는 제작기(NRO)입니다. SD카드의 롬을 찾아 사용자가 넣은 한글 패치를 입히고, 바로 실행하거나 홈 메뉴에 설치하거나 NSP로 저장합니다. 게임, 패치, 스위치 키는 들어 있지 않습니다. 설치와 NSP 저장에는 사용자의 `prod.keys`를 기기 안에서만 읽습니다.

- `src/` 프로그램. `plat_switch.cpp`와 `title.c`만 스위치 전용이고 나머지는 PC에서도 돕니다
- `test/app.sh` PC에서 단추 차례대로 눌러 화면을 그림으로 남기는 시험, `test/ci.sh` 웹판 제작기와 결과가 같은지 보는 시험
- 온라인 업데이트: `src/update.cpp`, `src/net_curl.cpp`. 새로 지원하는 게임의 엔진, 고친 엔진, 앱 코드를 이 저장소의 `ultra64nx-update` 가지에서 받습니다. 인증서를 확인하고, 목록에 적힌 확인값(SHA-256)과 다르면 쓰지 않습니다. 롬과 한글 패치는 다루지 않습니다
- 새 게임이나 새 엔진을 올리는 차례: `nsptool/games.json`과 `alias.json` 고치기 -> 엔진 빌드 -> (앱이 바뀌면 `CMakeLists.txt`의 버전 올리고 빌드) -> `publish.py 앱버전 바탕.nro 엔진폴더 출력폴더` -> 출력폴더를 `ultra64nx-update` 가지에 커밋
- `pack.py` 빌드한 바탕 NRO에 게임별 엔진과 목록을 넣는 도구. 오우거배틀 64 엔진의 소스는 `ob64-engine` 가지에 있습니다

## 라이선스

엔진 전체는 GPL-3.0입니다 (`LICENSE`). 사용한 프로젝트:

- N64Recomp/N64ModernRuntime (GPL-3.0), N64Recomp (MIT), sljit (BSD-2-Clause)
- lfarroco/ogre-battle-64-recomp (런타임 패치), Trinalord777/DK64Recomp-NX (스위치 계층, GPL-3.0)
- gonetz/GLideN64 (GPL-2.0), ares의 RSP 벡터 연산 (ISC), sse2neon (MIT)
- 울트라64NX가 쓰는 라이브러리: libnx (ISC), FreeType (FTL), libjpeg-turbo (IJG/BSD), curl, libpng, zlib, bzip2
