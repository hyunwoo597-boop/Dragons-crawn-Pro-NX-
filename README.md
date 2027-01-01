# N64 NSP 엔진

가지고 있는 N64 롬 하나를 닌텐도 스위치에 설치형 게임으로 넣을 때 함께 들어가는 실행 엔진입니다. **게임, 롬, 스위치 키는 들어 있지 않습니다.**

- 에뮬레이터: [mupen64plus-libretro-nx](https://github.com/libretro/mupen64plus-libretro-nx) (GPL-2.0-or-later). `tools/prep.sh`가 정해 둔 판을 받아 `patches/core.patch`로 고칩니다
- `src/` 화면·소리·버튼·세이브를 이어 주는 껍데기, `switch/` 스위치 계층, `nsptool/` 브라우저에서 동작하는 NSP 제작기
- `tests/` 공개 CPU 시험 롬(PeterLemon/N64)으로 ARM64 변환기를 확인합니다
- 게임 번호별 세이브 종류(`src/games.inc`)는 [ares](https://github.com/ares-emulator/ares)(ISC)와 mupen64plus.ini에서 뽑았습니다

전체 라이선스는 GPL-2.0입니다 (`LICENSE`). `switch/drm`은 switchbrew의 libdrm_nouveau(MIT)를 고친 것입니다.
