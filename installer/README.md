# PS4NX

PS4 게임 원본(복호화된 fPKG)을 스위치에서 바로 **SD카드에 설치**해 주는 홈브루예요. NSP 파일을 따로 만들지 않고, PC도 필요 없어요.

## 준비물

- 커펌 스위치 (Atmosphère) + **사인패치(sigpatches)**
- `sdmc:/switch/prod.keys`: Lockpick_RCM으로 **내 기기에서 뽑은 키**. 저장소나 배포물에는 키가 들어 있지 않아요.
- PS4 게임 **fPKG** (복호화된 PKG). 정품 PKG는 콘솔 키가 필요해서 풀 수 없어요.
- SD카드 여유 공간: 게임 크기 + 약 5% (exFAT 권장, FAT32도 분할 파일로 동작)

## 사용법

1. `PS4NX_installer.nro`를 `sdmc:/switch/`에 넣어요.
2. 게임 PKG를 `sdmc:/ps4nx/pkg/`에 넣어요. 업데이트 PKG도 같은 폴더에 넣으면 자동으로 합쳐요.
   - 이미 풀어 둔 게임 폴더는 `sdmc:/ps4nx/games/<이름>/`에 넣어도 돼요 (`eboot.bin`, `sce_sys/` 들어 있는 폴더).
3. 설치기를 **게임을 R 버튼을 누른 채 실행(타이틀 오버라이드)** 해서 열어요. 앨범으로 열면 큰 게임에서 메모리가 모자랄 수 있어요.
4. 게임을 고르면 **호환성 검사** 결과가 나와요. Ⓐ를 누르면 SD카드에 바로 설치해요 (DBI·Tinfoil 필요 없음).
5. 설치가 끝나면 홈 메뉴의 게임 아이콘으로 실행해요. 원본 PKG는 지워도 돼요.

세이브·설정·셰이더 캐시는 `sdmc:/switch/ps4nx/<타이틀ID>/`에 저장돼요. 게임 중 **L3+R3**로 설정 메뉴를 열 수 있어요 (한글).

정식판은 SD 카드에 게임 실행 로그, 충돌 로그, 설치 로그 또는 호환성 보고서를 생성하지 않습니다. 설치 오류와 호환성 결과는 설치기 화면에서 확인할 수 있습니다.

## 호환성 검사 읽는 법

- **100%**: 런타임이 그 게임에 필요한 PS4 시스템 함수를 모두 갖췄어요. 실행될 가능성이 높아요.
- **몇 개 없음**: 게임이 그 함수를 실제로 부르지 않으면 괜찮아요. 부르면 그 자리에서 멈춰요.
- **많이 없음**: 런타임에 기능을 더 넣어야 해요. Ⓧ로 목록을 보고 알려 주세요.

함수가 다 있어도 그래픽(셰이더)이나 게임별 동작 때문에 문제가 생길 수 있어요. 지금 확실히 돌아가는 게임은 드래곤즈 크라운 프로예요.

## 구성

| 폴더 | 내용 |
|---|---|
| `source/pkg.c` | PS4 fPKG 읽기 (`scripts/pkg_extract.py`를 C로 옮김) |
| `source/bootimg.c` | `boot.bin` 만들기 (`scripts/prepare_image.py`를 C로 옮김, 결과가 바이트 단위로 같음) |
| `source/nsp.c` | 설치 데이터 쓰기: 프로그램/컨트롤/메타 NCA, RomFS, IVFC 해시를 SD카드의 설치 공간(ncm)에 바로 써요. NSP 파일은 만들지 않아요 |
| `source/pipe.c` | 설치를 세 단계로 동시에 진행: PKG 읽기(최대 1MiB씩) → 압축 풀기·해시·암호화(코어마다 하나) → SD카드 쓰기. 버퍼는 처음에 한 번만 만들어 돌려 써요. 메모리가 모자라면 하나씩 처리하고, 결과는 똑같아요 |
| `source/convert.c` | 분석·호환성 검사·변환 |
| `source/main.c`, `ui.c` | 한글 화면 (스위치 내장 한글 글꼴) |
| `source/prompts.c` | 게임 안 버튼 그림을 스위치(A/B/X/Y, +/−, HOME)로: `romfs/prompts/<타이틀ID>.pxcpk` 패치를 설치하는 동안 적용 (SD의 원본은 그대로). `scripts/prompts/draw_switch.py`, `make_pxcpk.py`로 만들어요 |
| `tests/` | PC에서 돌리는 검사 (hactool로 NSP 검증, 합성 fPKG로 PKG 읽기 검증) |

빌드는 GitHub Actions가 해요: 런타임(Box64 + PS4 HLE + Mesa)을 NSO로 만들어 설치기 안에 넣고, 릴리스에 `PS4NX_installer.nro`를 올려요.

## 라이선스

GPL-2.0-or-later (런타임과 같음). NSP 형식은 hacBrewPack(ISC)을, PKG 형식은 shadPS4(GPL-2.0)를 따랐어요. stb_image(공개 도메인/MIT).

제작자 : 디시인사이드 스위치CFW 갤러리 -루카-
