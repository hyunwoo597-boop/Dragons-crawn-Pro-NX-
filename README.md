# N64 네이티브 엔진 (스위치)

N64ModernRuntime + GLideN64를 닌텐도 스위치 홈브루로 묶은 실행 엔진입니다. 에뮬레이터가 아니라, 켤 때 사용자의 롬에 있는 게임 코드를 기기 안에서 ARM64 기계어로 바꾸고 N64 시스템 함수는 엔진 함수로 잇습니다.

**게임 코드, 롬, 게임 데이터, 한글 패치는 들어 있지 않으며 이것만으로는 아무것도 실행되지 않습니다.**

- `src/`, `switch/` 모든 게임이 같이 쓰는 엔진
- `games/<이름>/` 게임마다 다른 것: 함수와 점프표의 주소 목록(코드 내용은 없음), 시스템 함수 자리, 설정
- `tools/mktable.py` 분석 결과로 주소 목록을 만드는 도구
- `tests/` 무작위 코드로 하는 변환기 시험 (게임 데이터를 쓰지 않음)

지원하는 게임: 신세기 에반게리온 (NEVJ), 동키콩 64 일본판 (NDOJ), 이상한 던전 풍래의 시렌 2 (NSIJ), 슈퍼로봇대전 64 (NS4J)

## 라이선스

엔진 전체는 GPL-3.0입니다 (`LICENSE`). 사용한 프로젝트:

- N64Recomp/N64ModernRuntime (GPL-3.0), N64Recomp (MIT), sljit (BSD-2-Clause)
- lfarroco/ogre-battle-64-recomp (런타임 패치), Trinalord777/DK64Recomp-NX (스위치 계층, GPL-3.0)
- gonetz/GLideN64 (GPL-2.0), ares의 RSP 벡터 연산 (ISC), sse2neon (MIT)
