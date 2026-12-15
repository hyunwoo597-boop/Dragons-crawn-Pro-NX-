# Dragon's Crown Pro — 파티 거래 (Party Trade) 인수인계

루카님께 전달하는 개발 결과물입니다. 공식 배포는 루카님 담당으로 알고 있습니다.

## ⚠️ 배포 전 필수: 서명 키 교체

소스에 내장된 공개키(`source/launcher/trade_sig.h`의 `kDevTradePubKey`)는 **시험용 키**입니다.
시험용 개인키를 가진 누구나 비정상 아이템에 서명할 수 있으므로, **공식 배포 전에 반드시**
새 키쌍을 만들어 공개키를 교체하세요. 절차는 `KEY-REPLACEMENT.md`를 보세요.
이 패키지에는 어떤 개인키도 들어 있지 않습니다.

## 기준 (Baseline)

- DQP-NX 15.1 gift test source (Party Gift 10 통합본) + 목록 표시 패치(DisplayFix)
- 빌드 태그: `ps4nx-312-trade20` (`source/src/nx/build_tag.c`)
- 구버전 단건 선물(형식 10) 경로는 제거했습니다. 양쪽 다 새 빌드여야 거래됩니다.
  SD의 `party09*` 폴더는 지워도 되는 찌꺼기입니다. `party11*`은 거래 기록입니다.

## 구현된 기능

- **파티 거래 (형식 11)**: 2인 비밀번호 방, 각자 장비 0~3개 + 골드 제안
  (한쪽 0개 가능, 양쪽 다 비면 거부), 상대 제안의 옵션 상세·접두사 이름 확인,
  제안 → 확인 2단계 (목록이 바뀌면 양쪽 제안·확인 모두 취소),
  양쪽 확인 후 각자 한 번의 자동 저장으로 교환, 같은 파티에서 반복 거래 가능
- **골드 거래**: 숫자 키보드 직접 입력, 입력 중 상대 화면에 "상대 골드 입력 중" 표시,
  잔액·상한(99,999,999) 검사, 연동 복사본까지 수정 후 저장 검증
- **옵션 상세 상시 표시**: 목록 왼쪽 / 상세 오른쪽, 옵션 색상(흰·노랑·초록·보라) 표시,
  접두사 포함 전체 이름 (예: "맹독의 ○○") — 접두사 규칙은 게임 데이터에서 확정
  (`docs/접두사-조사.md`)
- **비정상 아이템 서명 게이트**: 게임 생성 상한을 벗어난 장비는 개발자 서명이
  있어야만 거래 가능 (아래 기준 참조). UI에는 세부 사유 없이 빨간 글씨로
  "비정상 아이템 · 서명 필요"만 표시합니다 (기준을 보고 맞춰 만드는 것 방지).
- **생성초기장비 하드 차단**: 캐릭터 생성 초기 장비(비트31)는 서명이 있어도 거래 불가,
  사유 "생성초기장비" 표시 (`docs/비트31-조사.md`)
- **거래 기록 자동 정리**: 완료 기록 `party11_done_*` 최신 3개, 중단 기록 2개만 유지
- 제안/확인 버튼 세로 배치 ([제안] 나 상대 / [확인] 나 상대), 차단 사유 빨간 글씨

## 비정상 기준 (유지보수용 — UI에는 표시하지 않음)

`source/src/bag_preview.h`의 `dcgift::AbnormalReason` 기준입니다.
전부 게임 생성 코드/데이터 분석으로 정했습니다 (조사 문서 참조).

- 옵션 강도 >200, 음수, 비정수(소수점) — 정상 생성은 정수, 상한 200
- 같은 옵션 ID 중복
- 초록+보라 옵션 합계 >2, 노랑 포함 색상 옵션 합계 >3 (흰색 무제한)
- 색상 옵션 레벨 게이트: 초록/보라 및 엘리트 구간(532–978) 노랑은 Lv99만,
  일반 노랑은 Lv30 이상만 정상
- 옵션 개수 > 등급 상한 (S8/A7/B6/C5/D4/E4)
- 무기: 최대 공격 > 레벨 표 상한(Lv99=255), 최소 공격 > 최대×등급 비율
  (S100/A95/B85/C85/D80/E75% — 255/255는 S등급만 정상)
- 방어 장비: 방어력 > 레벨 표 상한(Lv99=75), p[81]≠5
  (액세서리 60 상한은 ID로 분류 불가해 오탐 방지로 공통 75 사용)
- 아이템 레벨 100 이상 (p[78]>98)

구조 검사는 서명과 무관하게 항상 차단합니다: 착용 중, 생성초기장비(비트31),
F29(미감정), S82(고정 장비), 내구도 비정상, 알 수 없는 옵션, 미사용 옵션 칸 오염 등.

## 실기 검증 상태 (2026-12-14~15, 사용자 실기)

검증 완료:
- 반복 거래, 양쪽 완료 표시, 접두사 이름 (게임 내 이름과 대조)
- 거래 기록 자동 정리 (done 폴더 3개 유지 확인)
- 골드 입력 중 상대 화면 문구, 골드만 거래, 0대1 등
- 비정상 아이템 무키 차단 + 빨간 사유 표시, 서명 거래 (키 있는 쪽 → 없는 쪽)
- 생성초기장비 차단, 정상 아이템 오탐 없음

미검증/주의:
- 기록 후 상대가 돌아오지 않는 경우의 보류 상태는 수동 확인 필요
  (티켓이 `party11/`에 남아 보류로 열림 — 설계 문서 참조)
- 3~4인 방 거래는 구현하지 않았습니다 (사용자 결정으로 취소)
- 액세서리 방어 60 상한, 내구도 최대 표는 미확정이라 기준에서 제외

## 빌드

Switch 빌드는 기존 방식 그대로입니다.

- devkitPro (switch-dev, switch-sdl2, switch-freetype, switch-libpng,
  switch-glad, switch-mesa) + git, python3, flex, bison, pkg-config
- `bash tools/build_nx.sh` — Box64, gpu 의존성, mesa-switch(Mesa 26.2.4,
  커밋 `0ff52079ca9e9e837ed27eb95a8d239f439a1864` + `patches/mesa-switch.patch`)를
  자동으로 받아 빌드합니다. 로그에 "Using mesa-switch OpenGL SDK"가 보여야 합니다.
- 결과물 `build-nx/bin/dragons_crown_pro.elf`를 `elf2nso`로 변환한 것이
  `atmosphere/contents/01C9940004FC2000/exefs/main` 입니다.
- 이 패키지의 `source/`에는 빌드 산출물과 받아오는 의존성(mesa-switch, box64,
  imgui 등)이 빠져 있습니다. 빌드 스크립트가 다시 받습니다.

## 호스트 테스트

`tests/`에 거래 로직/표시 로직 호스트 테스트가 있습니다.

```sh
# 표시/판정 테스트 (의존성 없음)
g++ -std=c++20 -Isource/src tests/gift_display_tests.cpp -o /tmp/gift_display_tests
/tmp/gift_display_tests

# 거래 코어 + 서명 테스트 (mbedtls 필요, 개인키 파일 인자 필요)
g++ -std=c++20 -Isource/src -Isource/launcher -I<portlibs>/include \
    tests/trade_tests.cpp source/src/net/crypto.cpp -lmbedcrypto -o /tmp/trade_tests
/tmp/trade_tests <개인키.pem>
```

서명 테스트용 개인키는 패키지에 없습니다. 본인 키쌍을 만들어 공개키를
교체한 뒤 그 개인키로 실행하세요 (`KEY-REPLACEMENT.md`).

## 문서

- `docs/다중거래-설계.md` — 프로토콜/상태 머신/as-built 기록 (trade1~20 경과)
- `docs/두문제-분석-2026-12-14.md` — 초기 문제 2개 분석
- `docs/접두사-조사.md`, `docs/비트31-조사.md`, `docs/옵션강도-조사.md`,
  `docs/공격방어-조사.md`, `docs/색상옵션-레벨-조사.md` — 게임 데이터 조사 근거
- `docs/보안-점검.md` — 소스 보안 점검 (백도어 흔적 없음, 업데이트/로비 주의점)
- `CHANGED-FILES.md` — 기준 소스 대비 변경/신규 파일 목록
- `TEST-CHECKLIST.md` — 실기 검증 체크리스트

---

## English summary

Party Trade (format 11) for Dragon's Crown Pro PS4NX, built on DQP-NX 15.1
gift test source + DisplayFix, build tag `ps4nx-312-trade20`.
Two-player trades: each side proposes 0–3 items + gold, sees the peer's
options and prefixed item names, propose → confirm flow (any list change
resets both sides), one autosave per side, repeat trades in the same party.
Items beyond legitimate generation caps ("abnormal") require an ECDSA P-256
developer signature; starter gear (bit31) is hard-blocked. The UI shows only
a generic red "비정상 아이템 · 서명 필요" without revealing which criterion
failed. Device-verified by the user (repeat trades, completion on both sides,
prefix names, record pruning, unsigned-block + signed trade).

**Before release:** the embedded public key in `source/launcher/trade_sig.h`
is a TEST key — generate a fresh P-256 keypair, replace `kDevTradePubKey`,
and keep the private key secret (see `KEY-REPLACEMENT.md`). No private key,
game files, saves, or editor originals are included in this package.
Build with `bash tools/build_nx.sh` (devkitPro; fetches Box64 and
mesa-switch Mesa 26.2.4 automatically).
