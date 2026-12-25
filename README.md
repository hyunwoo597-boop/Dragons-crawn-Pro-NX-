# ob64kr engine

N64ModernRuntime + GLideN64를 닌텐도 스위치 홈브루로 묶은 실행 엔진입니다.
**게임 코드, 롬, 게임 데이터, 한글 패치는 들어 있지 않으며 이것만으로는 아무것도 실행되지 않습니다.**

게임 코드는 사용자가 가진 롬(Ogre Battle 64 일본판. 카트리지판·버추얼 콘솔판, 코드가 조금 다른 판도 됩니다)에서 켤 때마다 기기 안에서 직접 변환합니다.

- `src/live.cpp` MIPS → ARM64/x86-64 변환기, `src/rsp_live.cpp` 소리·그림 처리기(RSP) 변환기
- `src/live_table.cpp` 함수와 점프표의 주소 목록 (코드 내용은 없음)
- `tests/` 무작위 코드로 하는 변환기 시험 (게임 데이터를 쓰지 않음)
- `nsptool/` 브라우저에서 동작하는 NSP 제작기

## 라이선스

엔진 전체는 GPL-3.0입니다 (`LICENSE`). 사용한 프로젝트:

- N64Recomp/N64ModernRuntime (GPL-3.0), N64Recomp (MIT), sljit (BSD-2-Clause)
- lfarroco/ogre-battle-64-recomp (런타임 패치), Trinalord777/DK64Recomp-NX (스위치 계층, GPL-3.0)
- gonetz/GLideN64 (GPL-2.0), ares의 RSP 벡터 연산 (ISC), sse2neon (MIT)
