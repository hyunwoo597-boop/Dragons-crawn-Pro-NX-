// SPDX-License-Identifier: GPL-2.0-or-later
#include "dcp_options_ui.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include "dcp_accent.h"
#include "dcp_options_menu.h"
#include "dcp_options_online.h"
#include "localization/ui_text.h"
#include "dcp_ping.h"
#include "dcp_mouse.h"
#include "runtime_pad_rumble.h"
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
extern "C" void dcp_graphics_recovery_request();
extern "C" int dcp_graphics_recovery_status();
#endif
#ifdef DCP_SWITCH_OPENGL_ONLY
#include "dcp_png.h"
#include "imgui_internal.h" // RegisterUserTexture
// PS4NX: the Options menu's background picture (assets/options/background.png, already blurred and darkened).
asm(".section .rodata\n"
    ".balign 16\n"
    ".hidden dcp_options_bg_png\n"
    ".global dcp_options_bg_png\n"
    "dcp_options_bg_png:\n"
    ".incbin \"" DCP_OPTIONS_BG_PATH "\"\n"
    ".hidden dcp_options_bg_png_end\n"
    ".global dcp_options_bg_png_end\n"
    "dcp_options_bg_png_end:\n"
    ".previous\n");
extern "C" const unsigned char dcp_options_bg_png[];
extern "C" const unsigned char dcp_options_bg_png_end[];
#ifdef __SWITCH__
// PS4NX: the Gameplay tab's rune magic combination chart (assets/options/rune_chart.png).
asm(".section .rodata\n"
    ".balign 16\n"
    ".hidden dcp_rune_chart_png\n"
    ".global dcp_rune_chart_png\n"
    "dcp_rune_chart_png:\n"
    ".incbin \"" DCP_RUNE_CHART_PATH "\"\n"
    ".hidden dcp_rune_chart_png_end\n"
    ".global dcp_rune_chart_png_end\n"
    "dcp_rune_chart_png_end:\n"
    ".previous\n");
asm(".section .rodata\n.balign 16\n"
    ".global dcp_illustrated_menu\n.global dcp_illustrated_end\ndcp_illustrated_menu:\n.incbin \"" DCP_CREDITS_DIR "/../options/illustrated_menu.png\"\n"
    "dcp_illustrated_end:\n.previous\n");
extern "C" const unsigned char dcp_illustrated_menu[], dcp_illustrated_end[];
extern "C" const unsigned char dcp_rune_chart_png[];
extern "C" const unsigned char dcp_rune_chart_png_end[];
// Embedded menu dragon artwork: global C linkage must match the assembler labels.
asm(".section .rodata\n.balign 16\n.hidden dcp_menu_dragon\n.global dcp_menu_dragon\ndcp_menu_dragon:\n"
    ".incbin \"" DCP_CREDITS_DIR "/../options/dragon_frame.png\"\n"
    ".hidden dcp_menu_dragon_end\n.global dcp_menu_dragon_end\ndcp_menu_dragon_end:\n.previous\n");
extern "C" const unsigned char dcp_menu_dragon[];
extern "C" const unsigned char dcp_menu_dragon_end[];
// PS4NX: the pictures shown one after another behind the credits roll (assets/credits/credits_N.jpg, 1280x720).
#define DCP_CREDIT_JPG(n)                                                                                                \
    asm(".section .rodata\n"                                                                                           \
        ".balign 16\n"                                                                                                 \
        ".hidden dcp_credit_jpg_" #n "\n"                                                                              \
        ".global dcp_credit_jpg_" #n "\n"                                                                              \
        "dcp_credit_jpg_" #n ":\n"                                                                                     \
        ".incbin \"" DCP_CREDITS_DIR "/credits_" #n ".jpg\"\n"                                                        \
        ".hidden dcp_credit_jpg_" #n "_end\n"                                                                          \
        ".global dcp_credit_jpg_" #n "_end\n"                                                                          \
        "dcp_credit_jpg_" #n "_end:\n"                                                                                 \
        ".previous\n");                                                                                                \
    extern "C" const unsigned char dcp_credit_jpg_##n[];                                                               \
    extern "C" const unsigned char dcp_credit_jpg_##n##_end[];
DCP_CREDIT_JPG(1)
DCP_CREDIT_JPG(2)
DCP_CREDIT_JPG(3)
DCP_CREDIT_JPG(4)
DCP_CREDIT_JPG(5)
DCP_CREDIT_JPG(6)
DCP_CREDIT_JPG(7)
DCP_CREDIT_JPG(8)
DCP_CREDIT_JPG(9)
DCP_CREDIT_JPG(10)
DCP_CREDIT_JPG(11)
DCP_CREDIT_JPG(12)
DCP_CREDIT_JPG(13)
#undef DCP_CREDIT_JPG
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "../../installer/source/third_party/stb_image.h"
#endif
#endif
#ifdef __SWITCH__
#include "../../launcher/class_portraits.h"
#include "../../launcher/cpk_patch.h"
#endif
#include "boss_battle.h"
#ifdef __SWITCH__
#include "trophies/trophy_runtime.h"
#endif
#ifdef DCP_SWITCH_OPENGL_ONLY
#include "nx/nx_platform.h"
#include "net/self_update.h"
#include "net/online_mods.h"
#ifdef __SWITCH__
#include "texhalf_prebuild.h"
#include "log_share.h"
#include "net/lobby_link.h"
#include "net/background.h"
#include "net/identity.h"
#include <sstream>
#include <mutex>
#include <stdexcept>
#include "qr_encode.h"
#endif
#include "mod_packs.h"
#include "gift_items.h"
#include "trade_core.h"
#include "party_gift.h"
#include "gift_autosave.h"
#include "dcp_touchscreen.h"
#include "voice_chat.h"

#ifdef DCP_SWITCH_OPENGL_ONLY
extern "C" const char ps4nx_build_tag[];
#include "../../src/nx/build_version.h"
#endif
#endif
#include "imgui.h"

namespace DcpOptionsUi {

namespace {

using DcpOptions::Page;

// Keep the legacy ps4nx-N tag for update matching; show the requested DQP-NX name to players.
std::string DisplayPatchVersion(const char* tag) {
    char shown[24];
    if (!ps4nx_version_text(tag, shown, sizeof shown)) return tag ? tag : "";
    return std::string("DQP-NX ") + shown;
}

constexpr uint32_t kChordButtons = (1u << SDL_GAMEPAD_BUTTON_LEFT_STICK) | (1u << SDL_GAMEPAD_BUTTON_RIGHT_STICK);

// The menu's text height as a share of the window height, so it reads the same from the couch at any size.
constexpr float kFontShareOfHeight = 1.0f / 46.0f;
constexpr float kWidthEm = 40.0f;
constexpr int kMinVisibleRows = 4;
// The footer reserves a line each for the restart banner and the status message, plus the hints line.
constexpr float kFooterOptionalLines = 2.0f;
constexpr char kArrowLeft[] = "\xE2\x80\xB9";
constexpr char kArrowRight[] = "\xE2\x80\xBA";

const ImVec4 kPanel(0.03f, 0.04f, 0.09f, 0.94f);
const ImVec4 kDim(0.64f, 0.66f, 0.76f, 1.0f);
const ImVec4 kShade(0.0f, 0.0f, 0.0f, 0.55f);
const ImVec4 kWarn(0.95f, 0.72f, 0.30f, 1.0f);
const ImVec4 kDoneBlue(0.38f, 0.66f, 1.0f, 1.0f);
const ImVec4 kReadyGreen(0.40f, 0.90f, 0.45f, 1.0f);

struct PadChord {
    uint32_t buttons = 0;
    dcp::menu::Chord chord{kChordButtons};
};
std::map<uint32_t, PadChord> pad_chords;

enum class Kind { Setting, NxSetting, Cheat, Info, Online, Restart, Update, ModPack, OnlineMods, OnlineMod, TexPrep, GraphicsRecovery, LogRecording, Chat, LogShare, RoomPin, GameLanguage, UiLanguage, Prompts, DeleteLogs, RuneChart, Credits, Leaderboard, MultiplayerRoom, Gift, Manual };
void SelectPage(Page page);
const char* NxUiText(const char* ko, const char* en, const char* ja) {
    const char* lang = std::getenv("DCP_UI_LANG");
    if (lang && std::strcmp(lang,"en")==0) return en;
    if (lang && std::strcmp(lang,"ja")==0) return ja;
    return ko;
}
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
void OpenSwitchLeaderboard(int category);
constexpr const char* board_titles[] = {"보스 배틀 순위","20보스 연속전 순위","캐릭터 순위","전투 기록 순위","트로피 순위","나의 기록","순위표 등록"};
constexpr const char* board_help[] = {
    "보스별 최단 클리어 시간을 확인합니다.", "20보스 연속전의 최단 클리어 시간을 확인합니다.",
    "한 캐릭터로 처치한 보스 종류 수를 비교합니다.", "보스 배틀 누적 승리 수를 비교합니다.", "획득한 트로피와 순위를 확인합니다.",
    "내가 달성한 기록을 확인합니다.", "A 버튼으로 내 기록 전체를 온라인 순위표에 등록합니다."
};
static_assert(std::size(board_titles)==std::size(board_help));
#ifdef __SWITCH__
// PS4NX: the Help tab, the settings manual (Korean) one item a row: name, value or button, one or two lines of help.
struct ManualItem { const char* label; const char* value; const char* help; const char* detail; const char* where; };
int manual_open = -1; // PS4NX: the Help item whose page is on screen, -1 none
constexpr ManualItem kManual[] = {
    {"[사용법] 설정 메뉴 열기", "L3 + R3", "게임 중 L 스틱과 R 스틱을 같이 누르면 설정 메뉴가 열립니다. B로 닫습니다.",
     "설정 메뉴는 게임 중 언제든 L 스틱과 R 스틱을 동시에 눌러(L3 + R3) 엽니다.\n\n메뉴가 열려 있는 동안 게임은 입력을 받지 않습니다. B 버튼으로 닫으면 하던 곳으로 돌아갑니다.\n\n대부분의 설정은 SD카드의 nx.ini에 바로 저장되므로, 따로 저장 버튼을 누를 필요가 없습니다.", "L3 + R3 (게임 중 어디서나)"},
    {"[사용법] 탭 이동", "L / R", "위쪽 탭을 옮깁니다. 설정 탭 안의 하위 탭은 십자키 좌우로 옮깁니다.",
     "L / R 버튼으로 위쪽 탭을 옮깁니다. 순서는 온라인 → 순위표 → 트로피 → 친구 → 공개 로비 → 설정 → 시스템 → 도움말입니다.\n\n설정 탭 안에는 그래픽 · 조작 · 게임플레이 · 모드 하위 탭이 있고, 십자키 좌우로 옮깁니다.\n\n십자키 위아래로 항목을 고르고 A로 선택하거나 값을 바꿉니다. 친구와 모드 항목에서는 X가 삭제입니다.", "설정 메뉴 전체 (L / R: 위쪽 탭, 십자키 좌우: 설정 하위 탭)"},
    {"[사용법] (재시작) 표시", "", "(재시작)이 붙은 설정은 시스템 탭의 게임 재시작 후에 적용됩니다.",
     "항목 옆에 (재시작)이 붙은 설정은 값을 바꿔도 바로 적용되지 않습니다.\n\n시스템 탭의 '게임 재시작'을 누르면 게임이 다시 켜지면서 적용됩니다. 이때 마지막 저장 이후의 진행은 사라지므로, 먼저 저장하고 재시작하세요.\n\n(재시작) 표시가 없는 설정은 바꾸는 즉시 적용됩니다.", "시스템 탭 › 게임 재시작"},
    {"[그래픽] 해상도", "", "휴대 모드는 720p 고정입니다. 이 설정은 독 모드에서만 쓰입니다.",
     "게임 화면을 그리는 해상도입니다.\n\n휴대 모드에서는 본체 화면이 720p라서 항상 720p로 그립니다. 여기서 1080p를 골라도 휴대 모드에서는 바뀌지 않습니다.\n\n독에 꽂아 TV로 할 때 이 설정이 쓰이고, 기본은 1080p입니다. 화면이 느리거나 버벅이면 720p로 내리세요.\n\n바꾼 뒤 게임을 재시작해야 적용됩니다.", "설정 탭 › 그래픽 › 해상도"},
    {"[그래픽] 큰 텍스처", "최적화 / 원본", "최적화는 큰 그림을 절반 해상도로 써서 멈춤과 그림 누락을 줄입니다.",
     "캐릭터와 스테이지에 쓰이는 4096픽셀짜리 큰 그림을 어떻게 다룰지 정합니다.\n\n최적화(기본): 큰 그림을 절반 해상도로 써서 그래픽 메모리를 4분의 1로 줄입니다. 오래 플레이할 때 멈춤이나 그림이 사라지는 현상이 크게 줄어듭니다. 화질 차이는 거의 느껴지지 않습니다.\n\n원본: 원래 크기 그대로 씁니다. 메모리가 부족해지면 멈출 수 있습니다.\n\n재시작 후 적용됩니다.", "설정 탭 › 그래픽 › 큰 텍스처"},
    {"[조작] 버튼 아이콘", "스위치 / PS", "게임 화면에 나오는 버튼 그림을 고릅니다.",
     "게임 안에 나오는 버튼 그림을 고릅니다.\n\n스위치: A B X Y 그림으로 나옵니다.\n플레이스테이션: × ○ □ △ 그림으로 나옵니다.\n\n버튼 그림만 바뀌고 실제 버튼 동작은 바뀌지 않습니다. 재시작 후 적용됩니다.", "설정 탭 › 조작 › 버튼 아이콘"},
    {"[조작] 일본식 메뉴 버튼", "켬 / 끔", "메뉴의 확인과 취소 버튼을 바꿉니다. 전투 조작은 그대로입니다.",
     "메뉴에서 확인 버튼과 취소 버튼을 서로 바꿉니다. 일본판 PS4와 같은 배치입니다.\n\n전투 중 조작은 바뀌지 않고, 메뉴에서만 바뀝니다.\n\n재시작 후 적용됩니다.", "설정 탭 › 조작 › 일본식 메뉴 버튼"},
    {"[조작] 컨트롤러 진동", "켬 / 끔", "컨트롤러 진동을 켜거나 끕니다.",
     "컨트롤러 진동을 켜거나 끕니다.\n\n공격을 맞거나 큰 기술을 쓸 때 진동이 옵니다. 끄면 배터리를 조금 아낄 수 있습니다.\n\n바로 적용됩니다.", "설정 탭 › 조작 › 컨트롤러 진동"},
    {"[조작] 버튼 배치", "", "스위치 버튼을 PS4의 × ○ □ △ 중 어느 동작에 쓸지 정합니다.",
     "스위치 버튼을 PS4의 × ○ □ △ 중 어느 동작에 쓸지 정합니다.\n\n기본: 스위치 배치 그대로 씁니다.\nA/B 바꾸기: A와 B의 동작을 서로 바꿉니다.\nA/B + X/Y 바꾸기: A와 B, X와 Y를 모두 바꿉니다.\n\n바로 적용되니 직접 눌러 보면서 편한 쪽을 고르세요.", "설정 탭 › 조작 › 버튼 배치"},
    {"[조작] 터치 포인터", "켬 / 끔", "켜면 화면을 터치한 곳으로 래니의 포인터가 바로 갑니다.",
     "화면 터치로 래니(도둑)의 포인터를 움직이는 방식을 정합니다. 보물 상자와 문을 열 때 쓰는 포인터입니다.\n\n켬: 화면을 터치한 곳으로 포인터가 바로 이동합니다.\n끔: 화면을 끌면 PS4 터치패드처럼 조금씩 움직입니다.\n\n휴대 모드에서만 터치를 쓸 수 있습니다. 바로 적용됩니다.", "설정 탭 › 조작 › 터치 포인터"},
    {"[조작] 채팅&대화 버튼", "", "음성 채팅 중 누르고 있으면 말하는 버튼을 정합니다.",
     "음성 채팅이 켜져 있을 때, 누르고 있는 동안 내 목소리가 전달되는 버튼을 고릅니다.\n\nZL / L 스틱 누르기 / R 스틱 누르기 / - 버튼 중에서 고릅니다.\n\n이 버튼을 누르고 있는 동안에는 게임에 입력되지 않으므로, 게임에서 자주 쓰지 않는 버튼을 고르세요.", "설정 탭 › 조작 › 채팅&대화 버튼"},
    {"[게임플레이] 음성 채팅", "켬 / 끔", "마이크로 같은 방의 스위치 사용자와 대화합니다. PC에는 들리지 않습니다.",
     "USB-C나 이어폰 단자에 꽂은 마이크로, 같은 온라인 방의 스위치 사용자와 목소리로 대화합니다.\n\n말할 때는 '채팅&대화 버튼'을 누르고 있으면 됩니다.\n\nPC와 안드로이드 사용자에게는 들리지 않고, 스위치끼리만 됩니다. 바로 적용됩니다.", "설정 탭 › 게임플레이 › 음성 채팅"},
    {"[게임플레이] 채팅", "켬 / 끔", "같은 방 플레이어와 문자로 대화합니다. ZL로 입력합니다.",
     "같은 온라인 방의 플레이어와 글자로 대화합니다. PC·안드로이드 사용자와도 됩니다.\n\n음성 채팅이 꺼져 있을 때 ZL을 한 번 누르면 메시지 입력창이 열리고, ZL을 빠르게 두 번 누르면 채팅 창이 열립니다.\n\n받은 메시지는 게임 화면과 보낸 사람 머리 위에 잠시 표시됩니다. 끄면 채팅을 전혀 쓰지 않습니다.", "설정 탭 › 게임플레이 › 채팅"},
    {"[게임플레이] 갤러리 열기", "켬 / 끔", "세이브를 바꾸지 않고 갤러리를 모두 엽니다.",
     "갤러리의 그림과 내용을 모두 볼 수 있게 엽니다.\n\n세이브 기록은 바꾸지 않습니다. 이 설정을 끄면 원래 열었던 만큼만 다시 보입니다.\n\n재시작 후 적용됩니다.", "설정 탭 › 게임플레이 › 갤러리 열기"},
    {"[게임플레이] 보스 배틀 켜기", "켬 / 끔", "여관 메뉴에 보스 배틀을 추가합니다. 온라인에서는 방장만 켜면 됩니다.",
     "용의 휴식처 여관 메뉴의 '모험자 보고' 다음에 보스 배틀을 추가합니다. 원하는 보스와 바로 싸울 수 있습니다.\n\n보스 배틀의 전투는 캠페인 진행에 영향을 주지 않습니다.\n\n온라인에서는 방장만 켜면 됩니다. 여관 메뉴를 다음에 열 때부터 적용됩니다.", "설정 탭 › 게임플레이 › 보스 배틀 켜기"},
    {"[게임플레이] 혼돈의 미궁 열기", "켬 / 끔", "마구간이 열리면 바로 혼돈의 미궁을 엽니다.",
     "마구간이 열리면 혼돈의 미궁을 바로 열어 줍니다.\n\n원래는 스토리를 더 진행해야 열리는 곳입니다. 층, 보상, 진행 방식은 게임 그대로입니다.\n\n재시작 후 적용됩니다.", "설정 탭 › 게임플레이 › 혼돈의 미궁 열기"},
    {"[게임플레이] 얼티밋 + 신기루의 탑", "켬 / 끔", "신전에서 얼티밋 난이도를 고를 수 있습니다. 끄기 전에 노멀로 되돌리세요.",
     "마구간이 열리면 신전에서 난이도를 얼티밋으로 바꿀 수 있게 합니다. 얼티밋에서는 마구간에서 신기루의 탑으로 갈 수 있습니다.\n\n클리어 기록은 바뀌지 않습니다.\n\n주의: 캐릭터가 얼티밋 상태에서 이 설정을 끄면 얼티밋에 그대로 남습니다. 끄기 전에 신전에서 노멀로 되돌려 두세요. 재시작 후 적용됩니다.", "설정 탭 › 게임플레이 › 얼티밋 + 신기루의 탑 열기"},
    {"[게임플레이] 룬 마법 조합", "A", "룬 3개로 어떤 마법이 되는지 표를 봅니다.",
     "A를 누르면 룬 마법 조합표가 화면에 나옵니다.\n\n바닥이나 벽에 새겨진 룬 2개와 내가 가진 룬 1개를 합쳐 3개를 고르면 마법이 발동합니다. 표에서 어떤 조합이 어떤 마법인지 볼 수 있습니다.\n\nA나 B로 닫습니다.", "설정 탭 › 게임플레이 › 룬 마법 조합"},
    {"[게임플레이] 세이브 넣기·가져오기", "A", "QR 코드를 휴대폰으로 찍어 세이브를 받거나 넣습니다. 넣은 뒤 재시작하세요.",
     "휴대폰으로 세이브 파일을 넣거나 가져옵니다.\n\nA를 누르고 화면의 QR 코드를 같은 와이파이에 연결된 휴대폰 카메라로 찍으세요.\n\n가져오기: 열린 페이지의 위쪽 버튼으로 스위치의 세이브를 zip 하나로 받습니다.\n넣기: 세이브 파일(여러 개나 zip도 가능)을 보내면 세이브 폴더에 바로 들어갑니다. 원래 세이브는 백업으로 남습니다.\n\n넣은 뒤에는 게임을 재시작하세요. 다시 A를 누르거나 메뉴를 닫으면 멈춥니다.", "설정 탭 › 게임플레이 › 휴대폰으로 세이브 넣기·가져오기"},
    {"[모드] 온라인 모드 받기", "A", "인터넷에서 모드를 받아 설치합니다. 재시작 후 적용됩니다.",
     "배포된 모드를 스위치에서 바로 받아 설치합니다. 휴대폰이 없어도 됩니다.\n\n목록에서 모드를 고르고 A를 누르세요. 받은 모드는 자동으로 켜지고, 같은 캐릭터의 다른 모드는 꺼집니다.\n\n받은 뒤 게임을 재시작하고, 시스템 탭의 '큰 텍스처 미리 준비'를 다시 실행하세요.", "설정 탭 › 모드 › 온라인 모드 받기"},
    {"[모드] 휴대폰에서 모드 받기", "A", "QR 코드를 휴대폰으로 찍고 모드 zip이나 .ftx/.mbs 파일을 보냅니다.",
     "휴대폰에 있는 모드 파일을 스위치로 바로 받습니다.\n\nA를 누르고 화면의 QR 코드를 같은 와이파이에 연결된 휴대폰으로 찍으세요. 열린 페이지에서 모드 zip이나 .ftx/.mbs 파일을 고르면 모드 폴더에 들어갑니다.\n\n받은 뒤 게임을 재시작하고, 시스템 탭의 '큰 텍스처 미리 준비'를 다시 실행하세요. 다시 A를 누르거나 메뉴를 닫으면 멈춥니다.", "설정 탭 › 모드 › 휴대폰에서 모드 받기"},
    {"[모드] 모드 켜기·삭제", "A / X 두 번", "A는 켜기/끄기, X 두 번은 삭제입니다. 재시작 후 적용됩니다.",
     "모드 탭에는 설치된 모드가 하나씩 줄로 나옵니다.\n\nA: 모드를 켜거나 끕니다.\nX 두 번: 모드를 SD카드에서 삭제합니다.\n\n설명칸에 모드의 파일 개수가 나옵니다. 켜고 끄거나 삭제한 뒤에는 게임을 재시작해야 적용됩니다.\n\n모드 폴더 위치: switch/ps4nx/CUSA10209/mods/", "설정 탭 › 모드 › (모드 이름 줄)"},
    {"[모드] 한국어 음성 고르기", "", "게임 옵션의 해설자에서 '한국어 음성'을 고르세요.",
     "해설 음성 모드를 설치하고 재시작하면, 게임 자체 옵션의 해설자 목록에 '한국어 음성'이 나옵니다.\n\n게임 옵션 › 시스템 설정 › 사운드의 해설자에서 고르면 됩니다. 다른 해설자를 고르면 원래 음성으로 돌아갑니다.\n\n모드를 끄거나 삭제하면 목록도 원래대로 돌아옵니다.", "게임 옵션 › 시스템 설정 › 사운드 › 해설자"},
    {"[시스템] 업데이트 확인", "A", "최신 버전을 받아 설치합니다. 설치 후 A로 재시작합니다.",
     "인터넷에서 최신 버전을 받아 설치합니다.\n\nA를 누르면 새 버전이 있는지 확인하고 내려받습니다. 설치가 끝나면 A를 한 번 더 눌러 재시작하세요.\n\n설명칸에 지금 설치된 버전과 새 버전이 표시됩니다. 설치형으로 깐 게임에서만 되고, 홈브루 메뉴로 실행한 경우에는 안 됩니다.", "시스템 탭 › 업데이트 확인"},
    {"[시스템] 메모리 최적화", "A", "글자나 그래픽이 깨질 때 누르면 그래픽 메모리를 비우고 글꼴을 다시 불러옵니다.",
     "글자나 그래픽이 깨질 때 누르는 기능입니다.\n\nA를 누르면 쓰지 않는 그래픽 메모리를 비우고, 글꼴 그림을 다시 불러옵니다. 처리하는 동안 화면이 잠시 멈출 수 있습니다.\n\n세이브와 온라인 연결에는 영향이 없습니다. 눌러도 그대로면 게임을 재시작하세요.", "시스템 탭 › 메모리 최적화"},
    {"[시스템] 로그 기록 활성화", "켬 / 끔", "오류를 제보할 때 켭니다. 켜면 로그 전송·삭제 항목이 나옵니다.",
     "게임과 오류 기록(로그)을 SD카드에 남길지 정합니다.\n\n오류를 제보할 때 켜 두면 원인을 찾을 수 있습니다. 켜면 '로그 파일 전송'과 '로그 파일 삭제' 항목이 나타납니다.\n\n로그 파일 전송: QR 코드를 휴대폰으로 찍어 최근 로그를 받습니다.\n로그 파일 삭제: A를 두 번 누르면 지금 실행 중인 로그를 빼고 지웁니다.\n\n재시작 후 적용되고, 끄면 새 로그를 만들지 않습니다.", "시스템 탭 › 로그 기록 활성화 (켜면 로그 파일 전송·삭제가 아래에 나옴)"},
    {"[시스템] CPU / GPU 부스트", "부스트 / 기본", "CPU와 GPU 클럭을 올려 더 부드럽게 돌립니다. 기본은 부스트입니다.",
     "스위치의 CPU, GPU, 메모리 속도를 정합니다.\n\n부스트(기본): CPU 1785MHz와 GPU·메모리를 순정 최고 속도로 올려 화면이 더 부드럽습니다.\n기본: 스위치 기본 속도로 돌립니다. 배터리가 조금 오래 가지만 느려질 수 있습니다.\n\n순정 범위 안의 속도라 기기에 무리가 없습니다. 바로 적용됩니다.", "시스템 탭 › CPU / GPU 부스트"},
    {"[시스템] 게임 재시작", "A", "(재시작) 설정을 적용합니다. 마지막 저장 이후 진행은 사라집니다.",
     "게임을 껐다가 다시 켭니다.\n\n(재시작)이 붙은 설정이나 모드를 바꾼 뒤에 눌러 적용합니다.\n\n마지막으로 저장한 뒤의 진행은 사라집니다. 먼저 마을에서 저장하고 누르세요.", "시스템 탭 › 게임 재시작"},
    {"[시스템] 시스템 언어", "", "메뉴와 안내 문구의 언어입니다. 게임 본문은 바뀌지 않습니다.",
     "이 설정 메뉴와 포트 안내 문구의 언어를 고릅니다. 한국어 · English · 日本語 중에서 고릅니다.\n\n게임 본문(대사, 게임 메뉴)의 언어는 바뀌지 않습니다.\n\n재시작 후 적용됩니다.", "시스템 탭 › 시스템 언어 (재시작)"},
    {"[시스템] 큰 텍스처 미리 준비", "A", "큰 텍스처를 미리 만들어 로딩을 줄입니다. 모드를 바꾼 뒤 다시 누르세요.",
     "큰 텍스처의 절반 해상도 사본을 미리 만들어 둡니다. 미리 만들어 두면 로딩 화면이 짧아지고 버벅임이 줄어듭니다.\n\n처음 한 번은 시간이 오래 걸리지만, 그동안에도 게임은 할 수 있습니다. 이미 만든 것은 건너뛰므로 두 번째부터는 금방 끝납니다.\n\n모드를 추가하거나 바꿨을 때만 다시 누르면 됩니다. 그래픽의 '큰 텍스처'가 최적화일 때만 의미가 있습니다.", "시스템 탭 › 큰 텍스처 미리 준비 (맨 아래)"},
    {"[온라인] 온라인 플레이", "켬 / 끔", "PC·안드로이드판과 같이 합니다. 게임 옵션의 크로스플레이도 켜 두세요.",
     "온라인 기능 전체를 켜거나 끕니다.\n\n켜면 PC판, 안드로이드판과 같은 서버에 접속해 함께 플레이할 수 있습니다.\n\n다른 기종의 방이 보이려면 게임 자체 옵션의 '크로스플레이'도 켜 두어야 합니다. 꺼져 있으면 스위치끼리만 보입니다.\n\n재시작 후 적용됩니다.", "온라인 탭 › 온라인 플레이"},
    {"[온라인] 온라인 이름", "A", "다른 사람에게 보이는 이름입니다. 앞에 NX_가 붙습니다.",
     "다른 플레이어에게 보이는 이름입니다.\n\n영문, 숫자, -, _ 로 16자까지 쓸 수 있습니다. 스위치 사용자라는 표시로 이름 앞에 NX_가 붙습니다.\n\nA를 눌러 바꿉니다. 재시작 후 적용됩니다.", "온라인 탭 › 온라인 이름"},
    {"[온라인] 온라인 서버", "A", "공식 서버와 우리 스위치 전용 서버 중에서 고릅니다.",
     "접속할 온라인 서버를 고릅니다.\n\n공식: PC판 개발자가 운영하는 서버입니다. PC·안드로이드 유저와 함께 플레이할 수 있습니다.\n\n스위치 전용: 우리가 운영하는 서버입니다. 스위치 유저끼리만 만나고, 신고받은 사람을 차단할 수 있습니다.\n\n친구 목록, 공개 로비, 보이는 방은 서버마다 따로 보관됩니다. 서버를 바꾸면 그쪽 친구 목록이 비어 보이지만 사라진 게 아니고, 되돌리면 그대로 나옵니다.", "온라인 탭 › 온라인 서버"},
    {"[온라인] 파티 거래", "A", "비밀번호 방 2인 파티에서 장비와 골드를 서로 바꿉니다.",
     "같은 방 파티원과 장비와 골드를 서로 바꿉니다.\n\n비밀번호를 건 방에서 2인 파티일 때만 쓸 수 있고, 둘 다 같은 버전이어야 합니다. 각자 착용하지 않은 장비 0~3개와 골드를 올립니다.\n\n상대가 올린 장비의 옵션과 이름을 확인한 뒤, 둘 다 [제안]과 [확인]을 누르면 교환됩니다. 목록을 바꾸면 양쪽 확인이 취소됩니다.\n\n교환이 끝나면 각자 한 번 자동 저장됩니다. 캐릭터 생성 초기 장비와 비정상 아이템은 거래할 수 없습니다.", "온라인 탭 › 파티 거래"},
    {"[온라인] 방 비밀번호", "A", "내가 여는 방의 숫자 4자리 비밀번호입니다. 비우면 해제됩니다.",
     "내가 여는 온라인 방에 숫자 4자리 비밀번호를 겁니다.\n\n비밀번호를 걸면 들어오는 사람은 먼저 비밀번호를 입력해야 하고, 모르면 들어올 수 없습니다. 비워 두면 비밀번호가 없어집니다.\n\n잠긴 방에 들어갈 때는 여기 적어 둔 비밀번호를 먼저 시도합니다. 파티 거래는 비밀번호 방에서만 됩니다.", "온라인 탭 › 방 비밀번호"},
    {"[순위표] 순위표 등록", "A", "내 기록 전체를 등록합니다. 순위표 화면에서 +는 이름 변경, Y 두 번은 삭제입니다.",
     "내 기록 전체를 스위치 온라인 순위표에 올립니다. 보스 시간, 20보스 연속전, 캐릭터, 전투 기록, 트로피가 모두 올라갑니다.\n\nA를 누르면 처음 한 번만 이름을 묻고, 그 뒤로는 순위표를 열 때 새 기록이 자동으로 올라갑니다.\n\n순위표 화면에서 + 버튼은 이름 바꾸기, Y를 두 번 누르면 서버의 내 기록을 지우고 등록을 멈춥니다. PC 순위와는 따로입니다.", "순위표 탭 › 순위표 등록 (맨 아래)"},
    {"[친구] 친구 추가", "A", "상대 친구 코드(XXXX-XXXX)를 입력해 요청을 보냅니다. X로 친구를 삭제합니다.",
     "친구를 추가하고 관리합니다.\n\n나의 친구 코드: 상대에게 알려 줄 내 코드입니다.\n친구 추가: 상대의 친구 코드(XXXX-XXXX)를 입력해 친구 요청을 보냅니다.\n친구 목록: 친구의 접속 상태와 기종이 나옵니다. A를 누르면 접속 중인 스위치판 친구에게 쪽지를 보내고, X를 누르면 그 친구를 삭제합니다.\n\n받은 쪽지는 채팅창에 나옵니다.", "친구 탭 › 나의 친구 코드 · 친구 추가 · 친구 목록"},
    {"[공개 로비] 이용자 목록", "A", "로비의 이용자에게 A로 친구 요청을 보냅니다.",
     "공개 로비에는 지금 온라인에 있는 다른 플레이어가 나옵니다. PC·안드로이드 사용자도 나옵니다.\n\n이름을 고르고 A를 누르면 친구 요청을 보냅니다. 이름 옆에는 상대 버전이 나옵니다.\n\n'로비 새로고침'으로 목록을 다시 읽습니다. 공개 로비는 방 찾기가 아니라 친구를 맺는 곳입니다. 친구가 된 뒤 함께 플레이하세요.", "공개 로비 탭 › 로비 새로고침 · 이용자 목록"},
    {"[문제 해결] 글자가 깨짐", "", "시스템 > 메모리 최적화를 누르고, 그래도 안 되면 재시작하세요.",
     "글자가 조각나거나 엉뚱한 글자로 깨져 보일 때는 이렇게 해 보세요.\n\n1. 시스템 탭에서 '메모리 최적화'를 누릅니다.\n2. 그래도 그대로면 시스템 탭의 '게임 재시작'을 누릅니다.\n3. 자주 생기면 '로그 기록 활성화'를 켜고, 증상이 생겼을 때 '로그 파일 전송'으로 받아 제보해 주세요.", "시스템 탭 › 메모리 최적화"},
    {"[문제 해결] 오래 하면 멈춤", "", "큰 텍스처를 최적화로 두고 큰 텍스처 미리 준비를 한 번 실행하세요.",
     "오래 플레이하면 멈추거나 그림이 사라질 때는 이렇게 해 보세요.\n\n1. 설정 › 그래픽의 '큰 텍스처'를 최적화로 둡니다.\n2. 시스템 탭의 '큰 텍스처 미리 준비'를 한 번 실행합니다.\n3. 그래도 생기면 '메모리 최적화'를 누르거나 게임을 재시작합니다.", "설정 탭 › 그래픽 › 큰 텍스처  /  시스템 탭 › 큰 텍스처 미리 준비"},
    {"[문제 해결] 다른 기종 방이 안 보임", "", "게임 옵션의 크로스플레이를 켜고 연결 테스트를 해 보세요.",
     "PC·안드로이드 사용자의 방이 안 보일 때는 이렇게 해 보세요.\n\n1. 게임 자체 옵션의 '크로스플레이'를 켭니다.\n2. 온라인 탭의 '온라인 플레이'가 켜져 있는지 확인합니다.\n3. 온라인 탭의 '연결 테스트'로 인터넷 연결을 확인합니다.\n\n같은 집 공유기를 쓰는 사람끼리는 서버를 거쳐 연결되므로 조금 늦게 붙을 수 있습니다.", "게임 옵션 › 크로스플레이  /  온라인 탭 › 온라인 플레이 · 연결 테스트"},
};
#endif
bool HandleSwitchLeaderboard();
void DrawSwitchLeaderboard(float em);
void ResetSwitchLeaderboard();
void OpenGift();
bool HandleGift();
void DrawGift(float em);
void ResetGift();
void RefreshLocalTrophies(bool force);
void DrawLocalTrophies(float em, float height);
int local_trophy_page=0;
constexpr int kLocalTrophiesPerPage=6;
std::vector<int> local_trophies;
#endif
constexpr size_t kChatOpenRow = 1000000; // Kind::Chat on the Online tab: opens the chat window

// PS4NX: the Room tab's chat lines, newest first, refreshed when a line arrives.
struct ChatCache {
    std::vector<RuntimeChatLine> lines;
    unsigned long long generation = ~0ull;
};
const std::vector<RuntimeChatLine>& ChatLines() {
    static ChatCache cache;
    static RuntimeChatLine buffer[RUNTIME_CHAT_MAX_LINES];
    unsigned long long generation = 0;
    const int count = runtime_chat_lines(buffer, RUNTIME_CHAT_MAX_LINES, &generation);
    if (generation != cache.generation) {
        cache.generation = generation;
        cache.lines.assign(buffer, buffer + count);
        std::reverse(cache.lines.begin(), cache.lines.end());
    }
    return cache.lines;
}

// One chat line as a row label: "Name: text", cut to fit a row.
std::string ChatLabel(const RuntimeChatLine& line, bool full) {
    std::string text = line.system ? std::string(dcp::Tr(line.text))
                                   : std::string(line.mine ? dcp::Tr("Me") : line.name) + ": " + line.text;
    if (full) return text;
    size_t at = 0, chars = 0;
    while (at < text.size() && chars < 38) {
        const unsigned char c = static_cast<unsigned char>(text[at]);
        at += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        ++chars;
    }
    return at < text.size() ? text.substr(0, at) + "..." : text;
}

struct RowRef {
    Kind kind;
    size_t index;
};

struct Info {
    std::string label;
    std::string value;
};

struct State {
#ifdef DCP_SWITCH_OPENGL_ONLY
    Page page = Page::Online;
    int settings_tab = 0;
    DcpOptions::FriendSection friend_section = DcpOptions::FriendSection::Registered;
#else
    Page page = Page::Display;
#endif
    int row = 0;
    int first = 0;
    bool focused = false;
    std::string status;
    bool chat_only = false; // PS4NX: opened by the chat shortcut (ZL): the Chat page alone, no picture behind
    bool chat_return = false; // opened from the Online tab's Chat row: B goes back there
};
State state;
#ifdef DCP_SWITCH_OPENGL_ONLY
using DcpOptions::FriendSection;
bool VisibleFriend(const DcpOptions::OnlineRow& row) {
    return !row.lobby_tab && row.friend_section == state.friend_section;
}
#endif
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
Page SettingsSection() { return DcpOptions::kSettingsTabs[size_t(state.settings_tab)]; }
constexpr const char* friend_tabs[] = {"Registered friends", "Add a friend", "Friend requests"};
static_assert(std::size(friend_tabs)==size_t(FriendSection::None));
bool HasSections(Page page) { return page == Page::Friends || page == Page::Settings; }
int SectionIndex() { return state.page==Page::Friends ? int(state.friend_section) : state.settings_tab; }
int SectionCount() {
    return state.page==Page::Friends ? int(std::size(friend_tabs)) : int(DcpOptions::kSettingsTabs.size());
}
void SelectSection(int index) {
    if (state.page==Page::Friends) state.friend_section = FriendSection(index);
    else if (state.page==Page::Settings) state.settings_tab = index;
    else return;
    state.row = state.first = 0;
    state.status.clear();
}
#endif
bool nx_restart_pending = false;

#ifdef DCP_SWITCH_OPENGL_ONLY
// The mod packs on the SD card, scanned again at most every two seconds while the menu is drawn.
std::filesystem::path ModsDir() { return std::filesystem::path(nx_platform_root()) / "mods"; }
std::vector<dcp::mods::Pack>& ModPacks(bool rescan = false) {
    static std::vector<dcp::mods::Pack> packs;
    static uint64_t scanned = 0;
    const uint64_t now = SDL_GetTicks();
    if (rescan || !scanned || now - scanned > 2000) {
        packs = dcp::mods::ListPacks(ModsDir(), true);
        scanned = now ? now : 1;
    }
    return packs;
}

// The mods published online, as the last list said.
std::vector<dcp::online_mods::Item> OnlineModItems() {
    std::vector<dcp::online_mods::Item> items;
    dcp::online_mods::List(&items, nullptr);
    return items;
}
std::string OnlineModName(const dcp::online_mods::Item& item) {
    return NxUiText(item.name_ko.c_str(), item.name_en.c_str(), item.name_en.c_str());
}
// An installed mod's name as published, in the menu's language; else its folder's name.
std::string ModName(const std::string& folder) {
    std::string ko, en;
    return dcp::online_mods::NameOf(ModsDir(), folder, &ko, &en) ? NxUiText(ko.c_str(), en.c_str(), en.c_str()) : folder;
}
dcp::online_mods::ItemState OnlineModState(const dcp::online_mods::Item& item, int* percent, std::string* error) {
    bool present = false;
    for (const dcp::mods::Pack& pack : ModPacks()) present = present || pack.name == item.folder;
    return dcp::online_mods::StateOf(item.folder, present, percent, error);
}
#endif
RuntimeOnlinePage online_page;
#ifdef DCP_SWITCH_OPENGL_ONLY
RuntimeOnlineSocial online_social;

// The Switch Online page: what the PC launcher's Online page offers, then the game's own Online rows.
std::vector<DcpOptions::OnlineRow> SwitchOnlineRows(const RuntimeOnlinePage& page, const RuntimeOnlineSocial& social) {
    using DcpOptions::OnlineAction;
    using DcpOptions::OnlineRow;
    std::vector<OnlineRow> rows;
    OnlineRow on{"Online play", social.enabled ? "On" : "Off",
                 "Plays with PC players through the PC port's online service. Applies after a restart."};
    on.lit = social.enabled != 0;
    on.action = OnlineAction::ToggleOnline;
    rows.push_back(std::move(on));
    OnlineRow name{"Online name", social.name,
                   "What other players see: up to 16 letters, digits, - or _. Press A to change it. Applies after a restart."};
    name.action = OnlineAction::EditName;
    rows.push_back(std::move(name));
    if (!social.enabled) {
#ifdef __SWITCH__
        OnlineRow unavailable{"Your friend code","Unavailable","Turn Online play On, then restart the game."};
        unavailable.friend_section = FriendSection::Add;
        rows.push_back(std::move(unavailable));
        OnlineRow disabled{"Add a friend", "Unavailable", "Turn Online play On, then restart the game."};
        disabled.friend_section = FriendSection::Add;
        disabled.action = OnlineAction::AddFriend;
        rows.push_back(std::move(disabled));
#endif
        return rows;
    }
    const char* code = social.friend_code[0] ? social.friend_code : page.friend_code;
    OnlineRow own_code{"Your friend code",
                    code[0]                                              ? std::string(code)
                    : social.link == RUNTIME_ONLINE_LINK_UNREACHABLE     ? std::string("Not available right now")
                                                                         : std::string("Connecting..."),
                    "Share this code so another player can add you."};
    own_code.friend_section = FriendSection::Add;
    rows.push_back(std::move(own_code));
    OnlineRow add{"Add a friend", "Press A", "Enter a friend's code (XXXX-XXXX) to send a request."};
    add.friend_section = FriendSection::Add;
    add.action = OnlineAction::AddFriend;
    rows.push_back(std::move(add));
#ifndef __SWITCH__
    OnlineRow early{"Early Story Online", social.early_story ? "On" : "Off",
                    "Opens online play right after the tutorial, so friends can join from the first story stage. Only the host needs it (experimental). In Hydeland, X opens the Network Menu. Applies after a restart."};
    early.lit = social.early_story != 0;
    early.action = OnlineAction::ToggleEarlyStory;
    rows.push_back(std::move(early));
#endif
    if (page.active) {
        const bool running = page.test == RUNTIME_ONLINE_TEST_RUNNING;
        const bool done = page.test == RUNTIME_ONLINE_TEST_DONE;
        const char* result = page.test_ready ? "Online test passed" : "Online test failed";
        const char* help = !done ? "Tests whether online play is available."
                                 : page.test_ready ? "You can use online play." : "Check your internet connection.";
        OnlineRow test{"Connection test", running ? "Testing..." : done ? result : "Run test", help};
        test.lit = done && page.test_ready;
        test.warn = done && !page.test_ready;
        test.action = running ? OnlineAction::None : OnlineAction::RunTest;
        rows.push_back(std::move(test));
    }
    // PS4NX: the public Lobby has its own tab and the player is always listed there (no On/Off row).
    OnlineRow refresh{"Refresh lobby", social.lobby_refreshing ? "Refreshing..." : "Press A",
                      social.lobby_problem[0] ? std::string(social.lobby_problem)
                                              : std::string("Reads the list of players in the public Lobby again.")};
    refresh.action = social.lobby_refreshing ? OnlineAction::None : OnlineAction::RefreshLobby;
    refresh.lobby_tab = true;
    rows.push_back(std::move(refresh));
    if (social.lobby_fetched && social.lobby_count == 0) {
        OnlineRow nobody{"Lobby", "Nobody else is listed right now.", ""};
        nobody.lobby_tab = true;
        rows.push_back(std::move(nobody));
    }
    for (int i = 0; i < social.lobby_count; ++i) {
        const RuntimeOnlineLobbyPlayer& p = social.lobby[i];
        const std::string version = p.version[0] ? std::string("v") + p.version : std::string();
        switch (p.relation) {
        // Friend requests are managed only on the Friends tab, using the social
        // snapshot's account IDs. Pending players and existing friends are not public candidates.
        case RUNTIME_ONLINE_LOBBY_INCOMING:
        case RUNTIME_ONLINE_LOBBY_PENDING:
        case RUNTIME_ONLINE_LOBBY_FRIEND:
            break;
        default: {
            OnlineRow ask{std::string(p.name), "Send request", version};
            ask.lit = true;
            ask.action = OnlineAction::LobbyRequest;
            ask.account = p.player;
            ask.lobby_tab = true;
            rows.push_back(std::move(ask));
            break;
        }
        }
    }
    // Stable online-first presentation. Keep the service's existing relative order within
    // each presence group; do not mutate the social snapshot or the public lobby.
    for (int online_first = 1; online_first >= 0; --online_first) {
        for (int i = 0; i < social.friend_count; ++i) {
            const RuntimeOnlinePlayer& p = social.friends[i];
            if (int(p.online != 0) != online_first) continue;
            const std::string status = p.status;
            const size_t cut = status.find(DcpOptions::kDetailSeparator);
            OnlineRow row{std::string(p.name), status.substr(0, cut),
                          cut == std::string::npos ? std::string() : status.substr(cut + DcpOptions::kDetailSeparator.size())};
            if (p.incompatible) row.value += "  \xC2\xB7  Incompatible";
#ifdef __SWITCH__
            if (p.online && p.level > 0 && p.character_class >= 0 && p.character_class < 6) {
                static const char* const kClasses[6] = {"Fighter", "Amazon", "Elf", "Dwarf", "Sorceress", "Wizard"};
                row.value += "  \xC2\xB7  " + std::string(dcp::Tr(kClasses[p.character_class])) + " Lv " + std::to_string(p.level);
            }
#endif
            row.lit = p.online != 0;
            row.warn = p.incompatible != 0;
            row.account = p.account;
            row.removable = p.account[0] != '\0';
            row.friend_section = FriendSection::Registered;
            if (p.online && row.removable) row.action = OnlineAction::SendNote;
#ifdef __SWITCH__
            // The help panel says what the friend plays on, nothing else: the buttons are in the footer. An offline friend's
            // system is not in the lobby's list; one seen online earlier in this run is remembered.
            {
                static std::map<std::string, std::string> seen;
                for (const std::string_view old : {"NSW", "Switch"}) {
                    if (row.help == old || row.help.rfind(std::string(old) + DcpOptions::kDetailSeparator, 0) == 0) {
                        row.help = "Nintendo Switch" + row.help.substr(old.size());
                        break;
                    }
                }
                if (!row.help.empty()) seen[row.account] = row.help;
                else if (const auto known = seen.find(row.account); known != seen.end()) row.help = known->second;
                else row.help = NxUiText("기종 정보 없음", "System unknown", "機種情報なし");
            }
#endif
            rows.push_back(std::move(row));
        }
    }
    // Keep confirmed online friends first, then offline friends, then pending requests.
    for (int i = 0; i < social.incoming_count; ++i) {
        const RuntimeOnlinePlayer& p = social.incoming[i];
        OnlineRow yes{std::string(p.name), "Accept", "Wants to be your friend."};
        yes.lit = true;
        yes.action = OnlineAction::Accept;
        yes.account = p.account;
        yes.friend_section = FriendSection::Requests;
        rows.push_back(std::move(yes));
        OnlineRow no{std::string(p.name), "Decline", "Wants to be your friend."};
        no.action = OnlineAction::Decline;
        no.account = p.account;
        no.friend_section = FriendSection::Requests;
        rows.push_back(std::move(no));
    }
    for (int i = 0; i < social.outgoing_count; ++i) {
        const RuntimeOnlinePlayer& p = social.outgoing[i];
        OnlineRow sent{std::string(p.name), "Request sent", "Press A to withdraw the request."};
        sent.action = OnlineAction::Decline;
        sent.account = p.account;
        sent.friend_section = FriendSection::Requests;
        rows.push_back(std::move(sent));
    }
    return rows;
}

// PS4NX: which lobby this session is on. Friends, the public lobby and the rooms you can see are kept per server, so
// an empty friend list after turning crossplay off is the other server's list, not a loss.
std::string LobbyLine(const RuntimeOnlineSocial& social) {
    return social.lobby_ours
        ? NxUiText("\xEC\x84\x9C\xEB\xB2\x84\x3A\x20\xEC\x8A\xA4\xEC\x9C\x84\xEC\xB9\x98\x20\xEC\xA0\x84\xEC\x9A\xA9", "Server: Switch only", "\xE3\x82\xB5\xE3\x83\xBC\xE3\x83\x90\xE3\x83\xBC\x3A\x20\x53\x77\x69\x74\x63\x68\x20\xE5\xB0\x82\xE7\x94\xA8")
        : NxUiText("\xEC\x84\x9C\xEB\xB2\x84\x3A\x20\xEA\xB3\xB5\xEC\x8B\x9D\x20\x28\x50\x43\xEC\x99\x80\x20\xED\x95\xA8\xEA\xBB\x98\x29", "Server: official (with PC)", "\xE3\x82\xB5\xE3\x83\xBC\xE3\x83\x90\xE3\x83\xBC\x3A\x20\xE5\x85\xAC\xE5\xBC\x8F");
}

std::string SwitchOnlineNote(const RuntimeOnlineSocial& social) {
    std::string status;
    if (social.notice[0]) status = social.notice;
    else if (!social.enabled) status = "Turn Online play On, then restart the game.";
    else if (social.link == RUNTIME_ONLINE_LINK_UNREACHABLE) status = "Cannot reach the online service right now.";
    else if (social.link != RUNTIME_ONLINE_LINK_UP) status = "Connecting to the online service...";
    else if (social.fetched && !social.friend_count && !social.incoming_count && !social.outgoing_count) status = "No friends yet.";
    const std::string tail = "Play online from the game's own Network menu.";
    const std::string head = LobbyLine(social);
    return head + "\n" + (status.empty() ? tail : status + "\n" + tail);
}
#endif
std::vector<DcpOptions::OnlineRow> online_rows;
std::string WithName(const char* english, const std::string& name);

// PS4NX: the game text languages of the Asia build (CUSA10209): its own Korean and Traditional Chinese, the port's
// English. Names in their own language, so each can be found whatever the menus are in.
struct GameLanguageChoice {
    const char* key;
    const char* name;
};
constexpr GameLanguageChoice kGameLanguages[] = {
    {"korean", "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4"},                 /* 한국어 */
    {"english", "English"},
    {"traditional_chinese", "\xE4\xB8\xAD\xE6\x96\x87 (\xE7\xB9\x81\xE9\xAB\x94)"}, /* 中文 (繁體) */
};
// PS4NX: the language of these menus (nx.ini UI_LANG, DCP_UI_LANG): it needs a restart, the fonts are built at start.
constexpr GameLanguageChoice kUiLanguages[] = {
    {"ko", "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4"}, /* 한국어 */
    {"en", "English"},
    {"ja", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E"}, /* 日本語 */
};
std::string ui_language; // what the menu set this run
std::string CurrentUiLanguage() {
    if (ui_language.empty()) {
        const char* v = std::getenv("DCP_UI_LANG");
        ui_language = v && *v ? v : "ko";
    }
    return ui_language;
}
// PS4NX: the Controls tab's Button icons (nx.ini PROMPTS): switch or playstation, laid over the game files at start.
std::string prompts_choice; // what the menu set this run
// PS4NX: System > Delete log files asks for a second A within this long.
std::chrono::steady_clock::time_point delete_logs_armed{};
constexpr auto kDeleteLogsConfirm = std::chrono::seconds(4);
bool DeleteLogsArmed() { return std::chrono::steady_clock::now() < delete_logs_armed; }
// PS4NX: the rune chart covers the screen while open; A or B closes it.
bool rune_chart_open = false;
bool multiplayer_room_open = false;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
bool transfer_warning_open = false;

// Only an actual multiplayer room blocks transfers. Being signed in is fine.
bool BlockRoomTransfer(int mode) {
    if (mode != LOG_SHARE_SAVES && mode != LOG_SHARE_MODS) return false;
    if (!runtime_chat_room(nullptr, nullptr)) return false;
    transfer_warning_open = true;
    return true;
}
#endif
// PS4NX: the makers' names rolling up the screen like a game's ending credits; A or B closes it.
bool credits_open = false;
std::chrono::steady_clock::time_point credits_started{};
// The value column's "press A" label: "A버튼" in Korean.
std::string PressA() {
#ifdef __SWITCH__
    return dcp::Tr("Press A");
#else
    return "A";
#endif
}
std::string CurrentPrompts() {
    if (prompts_choice.empty()) {
        const char* v = std::getenv("DCP_PROMPTS");
        if (!v || !*v) v = std::getenv("DCP_PROMPTS_INSTALLED"); // what the game files hold
        prompts_choice = v && std::string(v) == "playstation" ? "playstation" : "switch";
    }
    return prompts_choice;
}
std::string game_language; // read once from the settings file, then what the menu set
std::string CurrentGameLanguage() {
    if (game_language.empty()) {
        game_language = DcpSettings::ReadValue("text_language");
        if (game_language.empty()) game_language = "korean";
    }
    return game_language;
}

DcpOptions::Options& Model() {
    static DcpOptions::Options model{DcpSettings::Get()};
    return model;
}

std::string KeyName(int scancode) {
    const char* name = SDL_GetScancodeName(SDL_Scancode(scancode));
    return name && *name ? name : "-";
}

std::vector<Info> Hotkeys() {
#ifdef __SWITCH__
    return {}; // PS4NX: no shortcut rows on the Controls tab
#elif defined(DCP_SWITCH_OPENGL_ONLY)
    // The other shortcuts are keyboard keys.
    return {{dcp::Tr("Options menu"), "L3 + R3"}};
#endif
    const auto& settings = DcpSettings::Get();
    return {{dcp::Tr("Options menu"), KeyName(DcpOptions::kKey) + "  /  L3 + R3"},
            {dcp::Tr("Cheats menu"), KeyName(settings.menu_key)},
            {dcp::Tr("Display mode"), KeyName(settings.window_mode_key)},
            {dcp::Tr("Comms Wheel"), KeyName(settings.comms_key)},
            {dcp::Tr("Frame counter"), KeyName(DcpPing::kFpsKey)},
            {dcp::Tr("Ping (Online Play)"), KeyName(DcpPing::kPingKey)}};
}

bool Offered(const DcpOptions::Setting& setting) {
#ifdef DCP_SWITCH_OPENGL_ONLY
    // The listed build alone is not enough: only offer Boss Battle if all runtime hooks and save guards succeeded.
    if (setting.id == DcpOptions::Id::EnableBossBattle && !boss_battle_available()) return false;
    if (DcpOptions::SwitchHidden(setting.id)) {
        return false;
    }
#endif
    return DcpOptions::Available(setting, DcpSettings::Get());
}

std::vector<RowRef> RowsOf(Page page, const CheatRows& cheats) {
    std::vector<RowRef> rows;
#ifdef DCP_SWITCH_OPENGL_ONLY
#ifdef __SWITCH__
    if (page == Page::Settings) page = SettingsSection();
    if (page == Page::Rankings) {
        for (size_t i=0; i<std::size(board_titles); ++i) rows.push_back({Kind::Leaderboard,i});
        return rows;
    }
    if (page == Page::Online) {
        rows.push_back({Kind::MultiplayerRoom, 0});
        rows.push_back({Kind::Gift, 0}); // PS4NX: item gifting to a Switch party member
    }
    if (page == Page::Switch) {
        rows.push_back({Kind::Credits, 0}); // PS4NX: the makers first on the System tab
        rows.push_back({Kind::Update, 0});  // PS4NX: update second, right under the makers
        // PS4NX: Graphics memory recovery is not offered: it did not cure the garbled text it was for.
        rows.push_back({Kind::LogRecording, 0});
        const char* recording = std::getenv("DCP_LOG_RECORDING");
        if (recording && std::strcmp(recording, "1") == 0) {
            rows.push_back({Kind::LogShare, 0});
            rows.push_back({Kind::DeleteLogs, 0});
        }
    }
#endif
    for (size_t i = 0; i < DcpOptions::kNxSettings.size(); ++i) {
        if (DcpOptions::NxSettingOffered(page, DcpOptions::kNxSettings[i].env_key)) {
            rows.push_back({Kind::NxSetting, i});
        }
    }
#ifdef __SWITCH__
    if (page == Page::Online) {
        rows.push_back({Kind::RoomPin, 0});
    }
#endif
    if (page == Page::Switch) {
        for (const auto& setting : DcpOptions::kSettings) {
            if (setting.page == page && Offered(setting)) {
                rows.push_back({Kind::Setting, size_t(setting.id)});
            }
        }
#ifndef __SWITCH__
        rows.push_back({Kind::Update, 0}); // PS4NX: also installs game data 1.02 when it is missing
#endif
        rows.push_back({Kind::Restart, 0});
#ifdef __SWITCH__
        rows.push_back({Kind::UiLanguage, 0}); // PS4NX: the game text stays Korean
        rows.push_back({Kind::TexPrep, 0});    // PS4NX: big texture preparation last on the tab
#endif
    } else if (page == Page::Room) {
        rows.push_back({Kind::Chat, 0});
        for (size_t i = 0; i < ChatLines().size(); ++i) rows.push_back({Kind::Chat, i + 1});
    } else if (page == Page::Mods) {
#ifdef __SWITCH__
        rows.push_back({Kind::OnlineMods, 0}); // the published mods, each with its own row under it
        for (size_t i = 0, n = OnlineModItems().size(); i < n; ++i) rows.push_back({Kind::OnlineMod, i});
        rows.push_back({Kind::LogShare, 1}); // receive mods from a phone
#endif
        for (size_t i = 0; i < ModPacks().size(); ++i) rows.push_back({Kind::ModPack, i});
        rows.push_back({Kind::Restart, 0});
    } else
#endif
    if (page == Page::Controls) {
#ifdef __SWITCH__
        rows.push_back({Kind::Prompts, 0});
#endif
        for (const DcpOptions::Setting& setting : DcpOptions::kSettings) {
            if (setting.page == page && Offered(setting)) {
                rows.push_back({Kind::Setting, size_t(setting.id)});
            }
        }
        const size_t hotkeys = Hotkeys().size();
        for (size_t i = 0; i < hotkeys; ++i) {
            rows.push_back({Kind::Info, i});
        }
    } else if (page == Page::Cheats) {
        for (size_t i = 0; i < cheats.count; ++i) {
            rows.push_back({Kind::Cheat, i});
        }
    } else if (page == Page::Online
#ifdef DCP_SWITCH_OPENGL_ONLY
               || page == Page::Friends || page == Page::Lobby
#endif
    ) {
        for (size_t i = 0; i < online_rows.size(); ++i) {
#ifdef DCP_SWITCH_OPENGL_ONLY
            if (page == Page::Friends) {
                if (!VisibleFriend(online_rows[i])) continue;
            } else if (online_rows[i].friend_section != FriendSection::None) continue;
            if (online_rows[i].lobby_tab != (page == Page::Lobby)) continue;
#endif
            rows.push_back({Kind::Online, i});
        }
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (page == Page::Online) {
            // Keep action indices intact. Insert the preferred controls after
            // Community without allocating a second list each frame.
            using DcpOptions::OnlineAction;
            auto next = rows.begin() + 1;
            auto promote = [&](auto matches) {
                const auto it = std::find_if(next, rows.end(), matches);
                if (it == rows.end()) return;
                std::rotate(next, it, it + 1);
                ++next;
            };
            auto action = [&](OnlineAction wanted) {
                promote([&](const RowRef& r) {
                    return r.kind == Kind::Online && online_rows[r.index].action == wanted;
                });
            };
            action(OnlineAction::ToggleOnline);
            action(OnlineAction::EditName);
        }
#endif
    } else {
        for (const DcpOptions::Setting& setting : DcpOptions::kSettings) {
            if (setting.page == page && Offered(setting)) {
                rows.push_back({Kind::Setting, size_t(setting.id)});
            }
        }
    }
#ifdef __SWITCH__
    if (page == Page::Help) {
        for (size_t i = 0; i < std::size(kManual); ++i) rows.push_back({Kind::Manual, i});
        return rows;
    }
    if (page == Page::Gameplay) {
        rows.push_back({Kind::RuneChart, 0});
#ifdef DCP_SWITCH_OPENGL_ONLY
        rows.push_back({Kind::LogShare, 2}); // phone save import/export
        // The mod rows (receive from a phone, the packs, restart) moved to the Mods tab under Settings.
#endif
    }
#endif
    return rows;
}

// Each "  ·  " part on its own (a friend's presence, Incompatible, the character's class and level).
std::string TranslateOnlineValue(const std::string& value) {
    const std::string separator = "  \xC2\xB7  ";
    std::string out;
    size_t from = 0;
    while (true) {
        const size_t cut = value.find(separator, from);
        out += dcp::Tr(value.substr(from, cut == std::string::npos ? std::string::npos : cut - from));
        if (cut == std::string::npos) break;
        out += separator;
        from = cut + separator.size();
    }
    return out;
}

std::string TranslateFriendCount(const std::string& line) {
    const std::string tail = " more friends are listed in the launcher.";
    const size_t at = line.find(tail);
    if (at == std::string::npos || at == 0) {
        return dcp::Tr(line);
    }
    return line.substr(0, at) + " " + dcp::Tr("more friends are listed in the launcher.");
}

std::string TranslateLines(const std::string& text) {
    std::string out;
    size_t start = 0;
    while (true) {
        const size_t end = text.find('\n', start);
        out += TranslateFriendCount(text.substr(start, end == std::string::npos ? end : end - start));
        if (end == std::string::npos) {
            return out;
        }
        out += '\n';
        start = end + 1;
    }
}

std::string TranslateOnlineHelp(const std::string& text) {
    for (const std::string tail : {" Press A or Enter to run it.", " Press A or Enter to copy it."}) {
        const size_t at = text.find(tail);
        if (at != std::string::npos) {
            return dcp::Tr(text.substr(0, at)) + " " + dcp::Tr(tail.substr(1)) + DcpOptions::TranslateTestLines(text.substr(at + tail.size()));
        }
    }
    return dcp::Tr(text);
}

#ifdef DCP_SWITCH_OPENGL_ONLY
std::string NxShown(const DcpOptions::NxSetting& setting) {
    char var[64];
    std::snprintf(var, sizeof(var), "DCP_%s", setting.env_key);
    const char* env = std::getenv(var);
    if (!env || !*env) {
        if (std::strcmp(setting.env_key, "VSYNC") == 0) {
            return DcpSettings::Get().vsync ? "1" : "0";
        }
        return std::string(setting.choices[0].value);
    }
    return env;
}

void ChangeNx(const DcpOptions::NxSetting& setting, int direction) {
    const int idx = DcpOptions::ChoiceIndex(setting.choices, NxShown(setting));
    const int n = int(setting.choices.size());
    const int next = idx < 0       ? 0
                     : direction == 0 ? dcp::menu::NextChoiceWrapping(idx, n)
                                      : dcp::menu::StepChoice(idx, n, direction);
    if (next < 0 || next == idx) {
        return;
    }
    const std::string val_str(setting.choices[size_t(next)].value);
    const char* val = val_str.c_str();
    if (!nx_platform_save_ini(setting.env_key, val)) {
        state.status = "Could not save nx.ini.";
        return;
    }
    state.status.clear();
    if (setting.apply == DcpOptions::Apply::Restart) {
        nx_restart_pending = true;
    } else if (std::strcmp(setting.env_key, "VSYNC") == 0) {
        DcpSettings::Get().vsync = (std::strcmp(val, "0") != 0);
    } else if (std::strcmp(setting.env_key, "NX_BOOST") == 0) {
        nx_platform_set_boost(std::strcmp(val, "0") != 0 ? 1 : 0);
    } else if (std::strcmp(setting.env_key, "PAD_MAP") == 0) {
        runtime_pad_set_map(val);
    } else if (std::strcmp(setting.env_key, "VOICE") == 0 || std::strcmp(setting.env_key, "VOICE_PTT") == 0) {
        voice_chat_load_settings();
    } else if (std::strcmp(setting.env_key, "TOUCH_ABS") == 0) {
        dcp_touchscreen_set_absolute(std::strcmp(val, "0") != 0);
    }
}
#endif

std::string FormatSettingValue(std::span<const DcpOptions::Choice> choices, const std::string& shown) {
    const int index = DcpOptions::ChoiceIndex(choices, shown);
#ifdef DCP_SWITCH_OPENGL_ONLY
    // No arrows: left/right no longer change values on Switch, A cycles them.
    return index >= 0 ? std::string(dcp::Tr(std::string(choices[size_t(index)].label))) : shown;
#endif
    return index >= 0
               ? std::string(kArrowLeft) + "  " + std::string(dcp::Tr(std::string(choices[size_t(index)].label))) +
                     "  " + kArrowRight
               : std::string(kArrowLeft) + "  " + shown + "  " + kArrowRight;
}

std::string Label(const RowRef& row, const CheatRows& cheats) {
    switch (row.kind) {
    case Kind::Setting: return dcp::Tr(DcpOptions::kSettings[row.index].label);
#ifdef DCP_SWITCH_OPENGL_ONLY
    case Kind::NxSetting: return dcp::Tr(DcpOptions::kNxSettings[row.index].label);
#endif
    case Kind::Cheat: return dcp::Tr(cheats.view(row.index).label);
    case Kind::Info: return Hotkeys()[row.index].label;
    case Kind::Online: return dcp::Tr(online_rows[row.index].label);
    case Kind::Restart: return dcp::Tr("Restart game");
    case Kind::Update: return dcp::Tr(row.index ? "Game data update 1.02" : "Check for updates");
    case Kind::TexPrep: return dcp::Tr("Prepare big textures");
    case Kind::GraphicsRecovery: return dcp::Tr("Graphics memory recovery");
    case Kind::LogRecording: return dcp::Tr("Enable log recording");
    case Kind::LogShare:
        return dcp::Tr(row.index == 2 ? "Save files with a phone (put in / take out)" : row.index ? "Receive mods from a phone" : "Send log files");
    case Kind::RoomPin: return dcp::Tr("Room password");
    case Kind::GameLanguage: return dcp::Tr("Game language (restart)");
    case Kind::UiLanguage: return dcp::Tr("System language (restart)");
    case Kind::Prompts: return dcp::Tr("Button icons (restart)");
    case Kind::DeleteLogs: return dcp::Tr("Delete log files");
    case Kind::RuneChart: return dcp::Tr("Rune magic combinations");
    case Kind::Credits: return dcp::Tr("Credits");
    case Kind::MultiplayerRoom: return NxUiText("온라인 커뮤니티","Online community","オンラインコミュニティ");
    case Kind::Leaderboard:
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        { const char* titles[]={NxUiText("보스 배틀 순위","Boss battle rankings","ボスバトルランキング"),NxUiText("20보스 연속전 순위","20-boss streak rankings","20ボス連戦ランキング"),NxUiText("캐릭터 순위","Character rankings","キャラクターランキング"),NxUiText("전투 기록 순위","Battle record rankings","戦闘記録ランキング"),NxUiText("트로피 순위","Trophy rankings","トロフィーランキング"),NxUiText("나의 기록","My records","自分の記録"),NxUiText("순위표 등록","Register my records","記録を登録")}; return titles[row.index]; }
#else
        return dcp::Tr("Online Rankings");
#endif
    case Kind::Gift: return NxUiText("파티 거래", "Party trade", "アイテム交換");
#ifdef __SWITCH__
    case Kind::Manual: return row.index < std::size(kManual) ? kManual[row.index].label : "";
#else
    case Kind::Manual: return {};
#endif
    case Kind::Chat:
        if (row.index == kChatOpenRow) return dcp::Tr("Chat");
        if (row.index == 0) return dcp::Tr("Send message");
        return row.index <= ChatLines().size() ? ChatLabel(ChatLines()[row.index - 1], false) : std::string();
#ifdef DCP_SWITCH_OPENGL_ONLY
    case Kind::ModPack: return row.index < ModPacks().size() ? ModName(ModPacks()[row.index].name) : std::string();
    case Kind::OnlineMods: return dcp::Tr("Get mods online");
    case Kind::OnlineMod: {
        const std::vector<dcp::online_mods::Item> items = OnlineModItems();
        return row.index < items.size() ? "  " + OnlineModName(items[row.index]) : std::string();
    }
#else
    case Kind::ModPack:
    case Kind::OnlineMods:
    case Kind::OnlineMod: return {};
#endif
    }
    return {};
}

std::string Help(const RowRef& row, const CheatRows& cheats) {
    switch (row.kind) {
    case Kind::Setting: {
        const DcpOptions::Setting& setting = DcpOptions::kSettings[row.index];
#ifdef DCP_SWITCH_OPENGL_ONLY
        if (setting.id == DcpOptions::Id::FrameCounter) {
            return dcp::Tr("Shows the frame rate and frame time in a corner of the game.");
        }
        if (setting.id == DcpOptions::Id::RenderResolution) {
            return dcp::Tr("Used in the dock. Handheld is always 720p. 1080p is sharper but slower.");
        }
#endif
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        return dcp::Tr(setting.help); // Restart is already marked beside the setting.
#else
        return setting.apply == DcpOptions::Apply::Restart
                   ? std::string(dcp::Tr(setting.help)) + " " + dcp::Tr("Applies after a restart.")
                   : std::string(dcp::Tr(setting.help));
#endif
    }
#ifdef DCP_SWITCH_OPENGL_ONLY
    case Kind::NxSetting: {
        const DcpOptions::NxSetting& setting = DcpOptions::kNxSettings[row.index];
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        return dcp::Tr(setting.help); // Restart is already marked beside the setting.
#else
        return setting.apply == DcpOptions::Apply::Restart
                   ? std::string(dcp::Tr(setting.help)) + " " + dcp::Tr("Applies after a restart.")
                   : std::string(dcp::Tr(setting.help));
#endif
    }
#endif
    case Kind::Cheat: return cheats.view(row.index).help;
    case Kind::Info: return {};
    case Kind::Online: {
        std::string help = TranslateOnlineHelp(online_rows[row.index].help);
#ifndef __SWITCH__
        if (online_rows[row.index].removable) help += (help.empty() ? "" : "\n") + std::string(dcp::Tr("Press X to remove this friend."));
#endif
        return help;
    }
    case Kind::Restart:
        return dcp::Tr("Press A to close the game and start it again, so settings marked (restart) apply. Progress since "
                       "the last save is lost.");
    case Kind::Chat: {
        if (row.index == kChatOpenRow) {
            return dcp::Tr("Press A to open the chat window. ZL opens it too while voice chat is off.");
        }
        if (row.index > 0) {
            return row.index <= ChatLines().size() ? ChatLabel(ChatLines()[row.index - 1], true) : std::string();
        }
        char names[4][48];
        int count = 0;
        std::string help = dcp::Tr("Press A to type a message for everyone in your online room (up to 120 characters).");
        if (runtime_chat_room(names, &count)) {
            help += "\n" + std::string(dcp::Tr("In this room:"));
            for (int i = 0; i < count; ++i) help += std::string(i ? ", " : " ") + names[i];
        } else {
            help += "\n" + std::string(dcp::Tr("You are not in an online room. Open or join one from the game's Network Menu first."));
        }
        return help;
    }
    case Kind::RuneChart:
        return dcp::Tr("Press A to see which three runes make which spell. A or B closes it.");
    case Kind::Gift:
        return NxUiText("비밀번호 방 2인 전용 · 자동 저장 10 · 미착용 장비만 거래 가능합니다.", "Private party of two. Live transfer.", "二人のパーティーで使用。即時反映。");
    case Kind::MultiplayerRoom:
        return NxUiText("드래곤즈 크라운 온라인 커뮤니티에서 함께할 동료들을 찾아보세요.", "Find companions in the Dragon\'s Crown online community.", "ドラゴンズクラウンのオンラインコミュニティで仲間を見つけましょう。");
    case Kind::Leaderboard:
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        { const char* helps[]={NxUiText("보스별 최단 클리어 시간을 확인합니다.","View fastest clear times for each boss.","ボスごとの最短クリアタイムを確認します。"),NxUiText("20보스 연속전의 최단 클리어 시간을 확인합니다.","View the fastest 20-boss streak times.","20ボス連戦の最短クリアタイムを確認します。"),NxUiText("한 캐릭터로 처치한 보스 종류 수를 비교합니다.","Compare distinct bosses defeated by one character.","1キャラクターで倒したボスの種類数を比較します。"),NxUiText("보스 배틀 누적 승리 수를 비교합니다.","Compare total boss battle wins.","ボスバトルの累計勝利数を比較します。"),NxUiText("획득한 트로피와 순위를 확인합니다.","View earned trophies and rankings.","獲得したトロフィーと順位を確認します。"),NxUiText("내가 달성한 기록을 확인합니다.","View your own records.","自分の記録を確認します。"),NxUiText("A 버튼으로 내 기록 전체를 등록합니다.","Press A to register all your records.","Aで自分の記録をすべて登録します。")}; return helps[row.index]; }
#else
        return {};
#endif
    case Kind::Credits:
        return dcp::Tr("Press A to roll the makers' names up the screen like ending credits. A or B closes them.");
#ifdef __SWITCH__
    case Kind::Manual:
        return row.index < std::size(kManual) ? std::string("\xEC\x9C\x84\xEC\xB9\x98: ") + kManual[row.index].where + "\n" + kManual[row.index].help + "\nA \xEB\xB2\x84\xED\x8A\xBC: \xEC\x9E\x90\xEC\x84\xB8\xED\x9E\x88 \xEB\xB3\xB4\xEA\xB8\xB0" : std::string();
#else
    case Kind::Manual: return {};
#endif
    case Kind::DeleteLogs:
        return dcp::Tr("Press A twice to delete the old log files on the SD card: every run log but this run's, the start log and the crash log. Send log files first if they are needed.");
    case Kind::Prompts:
        return dcp::Tr("The button pictures the game shows: Switch (A B X Y) or PlayStation (\xC3\x97 \xE2\x97\x8B \xE2\x96\xA1 \xE2\x96\xB3). Takes effect when the game restarts.");
    case Kind::UiLanguage:
        return dcp::Tr("The language of these menus and the port's messages: Korean, English or Japanese. Takes effect when the game restarts.");
    case Kind::GameLanguage:
        return dcp::Tr("The language of the game's menus and subtitles: Korean and Traditional Chinese are the game's own, English is the port's translation. Spoken lines stay as they are. Takes effect when the game restarts.");
    case Kind::RoomPin:
        return dcp::Tr("Press A to set a 4-digit password (empty: none) for the rooms you open. A player joining one is asked for it first and cannot get in without it. Joining a locked room asks you for its password; one set here is tried first.");
    case Kind::LogShare:
        if (row.index == 2)
            return dcp::Tr("Press A and scan the QR code with a phone on the same Wi-Fi. Take out: the page's top button downloads the save on the Switch as one zip. Put in: send save files (one or several, or a zip) and they go into the game's save folder by themselves; the save there now is kept beside it as a backup. Restart the game after putting a save in. Press A again or close the menu to stop.");
        if (row.index)
            return dcp::Tr("Press A, scan the QR code with a phone on the same Wi-Fi and choose mod files (a mod zip, or .ftx/.mbs files) in the page that opens: they go straight into the mods folder. Restart the game afterwards, and run Prepare big textures again. Press A again or close the menu to stop.");
        return dcp::Tr("Press A to send the recent log files to a phone on the same Wi-Fi: scan the QR code with the phone's camera and tap a file in the page that opens. Press A again or close the menu to stop; it also stops after 5 minutes without use.");
    case Kind::LogRecording:
        return dcp::Tr("Turn on to record game and error logs. Turn off to stop creating or writing logs. Applies after restarting the game. Existing logs are kept.");
    case Kind::GraphicsRecovery:
        return dcp::Tr("Press A to release unused graphics memory and rebuild text textures. The game may briefly pause. Saves and online connection are not changed.");
    case Kind::TexPrep:
        return dcp::Tr("Press A to make the half-resolution copy of every big texture of the game now, so loading screens no longer make them. Done once is enough: press it again only after adding or changing mods; what is already made is skipped, so it finishes quickly. Takes a while the first time; the game stays playable. Needs Big textures set to Optimized.");
#ifdef DCP_SWITCH_OPENGL_ONLY
    case Kind::Update: {
        char detail[160];
        const int st = self_update_poll(nullptr, detail, sizeof(detail), row.index);
        std::string help = std::string(dcp::Tr("Press A to download the newest update from the internet and install it. Restart the game afterwards.")) +
                           "\n" + dcp::Tr("Installed version:") + " " + DisplayPatchVersion(ps4nx_build_tag);
        if (row.index) help = dcp::Tr("Download game data 1.02 for CUSA10209 and restart to apply.");
        if (st == SELF_UPDATE_FAILED && detail[0]) return dcp::Tr(detail);
        if (st == SELF_UPDATE_DONE) {
            help = std::string(dcp::Tr("Installed version:")) + " " + DisplayPatchVersion(ps4nx_build_tag);
            if (std::strncmp(detail, "ps4nx-", 6) == 0)
                help += "\n" + std::string(dcp::Tr("New version:")) + " " + DisplayPatchVersion(detail);
            else
                help += "\n" + std::string(dcp::Tr("Update installed."));
            help += std::string("  ") + dcp::Tr("Press A to restart now.");
        }
        if (st == SELF_UPDATE_NOT_INSTALLED) return dcp::Tr("Only the installed game (not the homebrew menu version) can update itself.");
        return help;
    }
    case Kind::ModPack: {
        const size_t files = row.index < ModPacks().size() ? ModPacks()[row.index].files : 0;
        return std::string(dcp::Tr("Press A to turn this mod on or off. Applies after a restart.")) + "\n" +
               dcp::Tr("Press X to delete this mod.") + "\n" + dcp::Tr("Files:") + " " + std::to_string(files);
    }
    case Kind::OnlineMods: {
        std::string error;
        if (dcp::online_mods::List(nullptr, &error) == dcp::online_mods::ListState::Failed)
            return std::string(dcp::Tr(error.c_str())) + "\n" + dcp::Tr("Press A to read the list again.");
        return dcp::Tr("Mods to download, listed below. Press A to read the list again.");
    }
    case Kind::OnlineMod: {
        const std::vector<dcp::online_mods::Item> items = OnlineModItems();
        if (row.index >= items.size()) return {};
        std::string error;
        const auto st = OnlineModState(items[row.index], nullptr, &error);
        if (st == dcp::online_mods::ItemState::Failed)
            return std::string(dcp::Tr(error.c_str())) + "\n" + dcp::Tr("Press A to try again.");
        if (st == dcp::online_mods::ItemState::Installed)
            return dcp::Tr("Installed. Turn it on or off in the mod list below.");
        return std::string(dcp::Tr("Press A to download and install this mod. Applies after a restart.")) + "\n" +
               dcp::Tr("Size:") + " " + std::to_string((items[row.index].size + 524288) >> 20) + "MB";
    }
#else
    case Kind::Update: return {};
    case Kind::ModPack:
    case Kind::OnlineMods:
    case Kind::OnlineMod: return {};
#endif
    }
    return {};
}

#ifdef DCP_SWITCH_OPENGL_ONLY
float note_line_width = 0.0f; // set by Draw: a note line is cut to it
constexpr int kNoteLines = 4;

// The one line a note takes on the Friends tab: "[Received] name: text", cut to the panel.
std::string NoteLine(const RuntimeChatLine& n) {
    std::string line = std::string("[") + dcp::Tr(n.mine ? "Sent" : "Received") + "] " + n.name + ": " + n.text;
    if (note_line_width <= 0.0f || ImGui::CalcTextSize(line.c_str()).x <= note_line_width) return line;
    const float room = note_line_width - ImGui::CalcTextSize("...").x;
    while (!line.empty() && ImGui::CalcTextSize(line.c_str()).x > room) {
        line.pop_back();
        while (!line.empty() && (uint8_t(line.back()) & 0xC0) == 0x80) line.pop_back(); // whole characters
        if (!line.empty() && (uint8_t(line.back()) & 0xC0) == 0xC0) line.pop_back();
    }
    return line + "...";
}

// The Friends tab's note: the latest notes, always the same number of lines so the panel keeps its size.
std::string FriendsNote() {
    RuntimeChatLine notes[kNoteLines];
    const int count = runtime_note_lines(notes, kNoteLines);
    std::string out = dcp::Tr("Notes");
    if (count == 0) out += std::string("\n") + dcp::Tr("No notes yet. Press A on an online friend to send one.");
    for (int i = count - 1; i >= 0; --i) out += "\n" + NoteLine(notes[i]); // newest first
    for (int i = std::max(count, 1); i < kNoteLines; ++i) out += "\n ";
    return out;
}
#endif

std::string NoteOf(Page page, const CheatRows& cheats) {
    if (page == Page::Cheats) {
        if (const char* unusable = cheats.unusable_note()) {
            return unusable;
        }
    }
#ifdef DCP_SWITCH_OPENGL_ONLY
#ifdef __SWITCH__
    // PS4NX: the Friends and public Lobby tabs say which lobby they are reading, so an empty list is understood as
    // the other server's rather than as lost friends.
    if (page == Page::Online && online_social.notice[0])
        return LobbyLine(online_social) + "\n" + TranslateLines(online_social.notice);
    if (page == Page::Friends) {
        const std::string head = LobbyLine(online_social) + "\n";
        if (online_social.notice[0]) return head + TranslateLines(online_social.notice);
        return state.friend_section == FriendSection::Registered ? head + FriendsNote() : head;
    }
    if (page == Page::Lobby) return LobbyLine(online_social);
    if (page != Page::Room) return {};
#endif
    if (page == Page::Online) return TranslateLines(SwitchOnlineNote(online_social));
    if (page == Page::Friends) return FriendsNote();
    if (page == Page::Mods && ModPacks().empty())
        return std::string(dcp::Tr("No mods found.")) + "\n" + dcp::Tr(DcpOptions::PageNote(page));
#endif
    return TranslateLines(page == Page::Online ? DcpOptions::OnlineNote(online_page) : std::string(DcpOptions::PageNote(page)));
}

float RowHeight(float em) {
    return ImGui::GetFrameHeight() + em * 0.3f;
}

// PS4NX: help and note text, wrapped by words with roomier lines (Korean glyphs are taller than the font's line) and
// drawn bright with a shadow so it reads over the picture behind the menu.
const ImVec4 kHelpText(1.0f, 0.95f, 0.78f, 1.0f);
constexpr float kHelpLineFactor = 1.45f;

std::vector<std::string> WrapLines(const std::string& text, float wrap_width) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t newline = text.find('\n', start);
        const std::string paragraph = text.substr(start, newline == std::string::npos ? std::string::npos : newline - start);
        std::string line;
        size_t at = 0;
        while (at < paragraph.size()) {
            size_t space = paragraph.find(' ', at);
            if (space == std::string::npos) space = paragraph.size();
            const std::string word = paragraph.substr(at, space - at);
            const std::string tried = line.empty() ? word : line + " " + word;
            if (!line.empty() && ImGui::CalcTextSize(tried.c_str()).x > wrap_width) {
                lines.push_back(line);
                line = word;
            } else {
                line = tried;
            }
            at = space + 1;
        }
        lines.push_back(line);
        if (newline == std::string::npos) break;
        start = newline + 1;
    }
    return lines;
}

float WrappedHeight(const std::string& text, float wrap_width) {
    if (text.empty()) return 0.0f;
    const float line = ImGui::GetTextLineHeight() * kHelpLineFactor;
    return float(WrapLines(text, wrap_width).size()) * line;
}

void Change(const RowRef& row, int direction, const CheatRows& cheats) {
    switch (row.kind) {
    case Kind::Setting: {
        const DcpOptions::Id id = DcpOptions::Id(row.index);
        const DcpOptions::Outcome outcome = direction == 0 ? Model().Cycle(id) : Model().Step(id, direction);
        state.status = outcome.changed && !outcome.saved ? "Could not save the settings." : std::string();
        if (outcome.changed && id == DcpOptions::Id::ControllerRumble) {
            runtime_pad_rumble_changed();
        }
        if (outcome.changed && id == DcpOptions::Id::MouseControls) {
            dcp_mouse_set_enabled(dcp_mouse_global(), DcpSettings::Get().mouse_controls ? 1 : 0);
        }
        if (outcome.changed && id == DcpOptions::Id::MouseSensitivity) {
            dcp_mouse_set_sensitivity(dcp_mouse_global(), DcpSettings::Get().mouse_sensitivity);
        }
        if (outcome.changed && id == DcpOptions::Id::EnableBossBattle) {
            boss_battle_set_enabled(DcpSettings::Get().enable_boss_battle ? 1 : 0);
        }
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        // PS4NX: the handheld screen is 720p, so 1080p there costs frames and shows nothing more. Say so whichever
        // way the row was just moved, because the value it now holds is the one that will not apply here.
        if (id == DcpOptions::Id::RenderResolution && nx_platform_handheld() &&
            DcpSettings::Get().render_resolution == "native") {
            state.status = dcp::Tr("Handheld stays at 720p. 1080p is used in the dock.");
        }
#endif
        break;
    }
#ifdef DCP_SWITCH_OPENGL_ONLY
    case Kind::NxSetting: ChangeNx(DcpOptions::kNxSettings[row.index], direction); break;
#endif
    case Kind::Cheat: cheats.activate(row.index, direction); break;
    case Kind::Info: break;
    case Kind::Manual:
#ifdef __SWITCH__
        if (direction == 0 && row.index < std::size(kManual)) manual_open = int(row.index);
#endif
        break;
    case Kind::Restart:
#ifdef DCP_SWITCH_OPENGL_ONLY
        if (direction == 0) nx_platform_restart();
#endif
        break;
    case Kind::LogRecording:
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (direction == 0) {
            const char* saved = std::getenv("DCP_LOG_RECORDING");
            const bool on = saved && std::strcmp(saved, "1") == 0;
            if (nx_platform_save_ini("LOG_RECORDING", on ? "0" : "1")) {
                nx_restart_pending = true;
                state.status.clear();
                if (on) {
                    delete_logs_armed = {};
                    LogShareStatus st{};
                    log_share_status(&st);
                    if (st.running && st.mode == LOG_SHARE_LOGS) log_share_stop();
                }
            } else {
                setenv("DCP_LOG_RECORDING", on ? "1" : "0", 1);
                state.status = "Could not save nx.ini.";
            }
        }
#endif
        break;
    case Kind::GraphicsRecovery:
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (direction == 0) dcp_graphics_recovery_request();
#endif
        break;
    case Kind::TexPrep:
#ifdef __SWITCH__
        if (direction == 0) texhalf_prebuild_start();
#endif
        break;
    case Kind::RuneChart:
        if (direction == 0) rune_chart_open = true;
        break;
    case Kind::Gift:
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (direction == 0) OpenGift();
#endif
        break;
    case Kind::MultiplayerRoom:
        if (direction == 0) multiplayer_room_open = true;
        break;
    case Kind::Leaderboard:
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (direction == 0) OpenSwitchLeaderboard(int(row.index));
#endif
        break;
    case Kind::Credits:
        if (direction == 0) {
            credits_open = true;
            credits_started = std::chrono::steady_clock::now();
        }
        break;
    case Kind::DeleteLogs:
#ifdef __SWITCH__
        if (direction == 0) {
            if (!DeleteLogsArmed()) {
                delete_logs_armed = std::chrono::steady_clock::now() + kDeleteLogsConfirm;
                state.status.clear();
                break;
            }
            delete_logs_armed = {};
            LogShareStatus st;
            log_share_status(&st);
            if (st.running && st.mode == LOG_SHARE_LOGS) log_share_stop(); // the page would list files that are gone
            long long freed = 0;
            const int deleted = log_share_delete_logs(&freed);
            char size[32];
            std::snprintf(size, sizeof size, "%.1f MB", double(freed) / (1024.0 * 1024.0));
            state.status = deleted ? std::string(dcp::Tr("Log files deleted:")) + " " + std::to_string(deleted) + " (" + size + ")"
                                   : std::string("There were no old log files.");
        }
#endif
        break;
    case Kind::Prompts: {
#ifdef __SWITCH__
        const std::string next = CurrentPrompts() == "switch" ? "playstation" : "switch";
        if (nx_platform_save_ini("PROMPTS", next.c_str())) {
            prompts_choice = next;
            nx_restart_pending = true;
            state.status.clear();
        } else {
            state.status = "Could not save nx.ini.";
        }
#endif
        break;
    }
    case Kind::UiLanguage: {
#ifdef __SWITCH__
        const std::string now = CurrentUiLanguage();
        size_t at = 0;
        for (size_t i = 0; i < std::size(kUiLanguages); ++i)
            if (now == kUiLanguages[i].key) at = i;
        const size_t count = std::size(kUiLanguages);
        at = (at + (direction < 0 ? count - 1 : 1)) % count;
        if (nx_platform_save_ini("UI_LANG", kUiLanguages[at].key)) {
            ui_language = kUiLanguages[at].key;
            nx_restart_pending = true;
            state.status.clear();
        } else {
            state.status = "Could not save nx.ini.";
        }
#endif
        break;
    }
    case Kind::GameLanguage: {
        const std::string now = CurrentGameLanguage();
        size_t at = 0;
        for (size_t i = 0; i < std::size(kGameLanguages); ++i)
            if (now == kGameLanguages[i].key) at = i;
        const size_t count = std::size(kGameLanguages);
        at = (at + (direction < 0 ? count - 1 : 1)) % count;
        if (DcpSettings::SaveEntries({{"text_language", kGameLanguages[at].key}})) {
            game_language = kGameLanguages[at].key;
            nx_restart_pending = true;
            state.status.clear();
        } else {
            state.status = "Could not save the settings file.";
        }
        break;
    }
    case Kind::RoomPin:
#ifdef __SWITCH__
        if (direction == 0) {
            const char* now = std::getenv("DCP_ROOM_PIN");
            char typed[16] = {};
            if (nx_platform_keyboard_digits(now ? now : "", dcp::Tr("Room password: 4 digits (empty: none)"), 4, typed,
                                            sizeof(typed)) == 1) {
                const size_t len = std::strlen(typed);
                bool digits = true;
                for (size_t i = 0; i < len; ++i) digits = digits && typed[i] >= '0' && typed[i] <= '9';
                if (len != 0 && (len != 4 || !digits)) state.status = "The room password is 4 digits.";
                else if (!nx_platform_save_ini("ROOM_PIN", typed)) state.status = "Could not save nx.ini.";
                else state.status.clear();
            }
        }
#endif
        break;
    case Kind::LogShare:
#ifdef __SWITCH__
        if (direction == 0) {
            LogShareStatus st;
            log_share_status(&st);
            const int mode = row.index == 2 ? LOG_SHARE_SAVES : row.index ? LOG_SHARE_MODS : LOG_SHARE_LOGS;
#ifdef DCP_SWITCH_OPENGL_ONLY
            if (BlockRoomTransfer(mode)) {
                if (st.running && (st.mode == LOG_SHARE_SAVES || st.mode == LOG_SHARE_MODS)) log_share_stop();
                state.status.clear();
                break;
            }
#endif
            if (st.running && st.mode == mode) log_share_stop();
            else if (!log_share_start_mode(mode)) state.status = "Not connected to Wi-Fi.";
            else state.status.clear();
        }
#endif
        break;
    case Kind::Chat:
#ifdef DCP_SWITCH_OPENGL_ONLY
        if (direction == 0 && row.index == kChatOpenRow) {
            state.chat_only = true;
            state.chat_return = true;
            SelectPage(Page::Room);
            break;
        }
        if (direction == 0 && row.index == 0) {
            char names[4][48];
            int count = 0;
            if (!runtime_chat_room(names, &count)) {
                state.status = "You are not in an online room.";
                break;
            }
            char typed[512] = {};
            if (nx_platform_keyboard("", dcp::Tr("Message to the room"), 120, typed, sizeof(typed)) == 1 && typed[0]) {
                state.status = runtime_chat_send(typed) ? std::string() : "The message was not sent.";
            }
        }
#endif
        break;
    case Kind::ModPack:
#ifdef DCP_SWITCH_OPENGL_ONLY
        if (direction == 0 && row.index < ModPacks().size()) {
            std::vector<dcp::mods::Pack>& packs = ModPacks();
            const std::vector<dcp::mods::Pack> before = packs;
            int turned_off = 0;
            if (packs[row.index].enabled) packs[row.index].enabled = false;
            else turned_off = dcp::mods::EnableExclusive(ModsDir(), packs, row.index);
            if (dcp::mods::SavePacks(ModsDir(), packs)) {
                nx_restart_pending = true;
                state.status = turned_off ? "Other mods for the same character were turned off." : std::string();
            } else {
                packs = before;
                state.status = "Could not save the settings.";
            }
        }
#endif
        break;
    case Kind::OnlineMods:
#ifdef DCP_SWITCH_OPENGL_ONLY
        if (direction == 0) dcp::online_mods::Load(ModsDir(), true);
#endif
        break;
    case Kind::OnlineMod:
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (direction == 0) {
            const std::vector<dcp::online_mods::Item> items = OnlineModItems();
            if (row.index >= items.size()) break;
            const auto st = OnlineModState(items[row.index], nullptr, nullptr);
            if (st == dcp::online_mods::ItemState::Installed || st == dcp::online_mods::ItemState::Downloading ||
                st == dcp::online_mods::ItemState::Installing)
                break;
            if (BlockRoomTransfer(LOG_SHARE_MODS)) {
                state.status.clear();
                break;
            }
            state.status = dcp::online_mods::Install(ModsDir(), items[row.index].folder)
                               ? std::string() : "Another download is running.";
        }
#endif
        break;
    case Kind::Update:
#ifdef DCP_SWITCH_OPENGL_ONLY
        if (direction == 0) {
            if (self_update_poll(nullptr, nullptr, 0,row.index) == SELF_UPDATE_DONE) nx_platform_restart();
            else self_update_start(ps4nx_build_tag,row.index);
        }
#endif
        break;
    case Kind::Online:
        if (direction != 0) {
            break;
        }
        switch (online_rows[row.index].action) {
        case DcpOptions::OnlineAction::CopyCode:
            SDL_SetClipboardText(online_page.friend_code);
            state.status = "Friend code copied.";
            break;
        case DcpOptions::OnlineAction::RunTest: runtime_online_page_run_test(); break;
#ifdef DCP_SWITCH_OPENGL_ONLY
        case DcpOptions::OnlineAction::ToggleOnline:
            if (runtime_online_save_enabled(online_social.enabled ? 0 : 1)) {
                nx_restart_pending = true;
                state.status.clear();
            } else {
                state.status = "Could not save the settings.";
            }
            break;
        case DcpOptions::OnlineAction::ToggleEarlyStory:
            if (runtime_online_save_early_story(online_social.early_story ? 0 : 1)) {
                nx_restart_pending = true;
                state.status.clear();
            } else {
                state.status = "Could not save the settings.";
            }
            break;
        case DcpOptions::OnlineAction::EditName: {
            char typed[64] = {};
            const std::string prompt = std::string("NX_ + ") + dcp::Tr("Online name: letters, digits, - or _");
            const char* suffix = std::strncmp(online_social.name, "NX_", 3) == 0 ? online_social.name + 3
                               : std::strncmp(online_social.name, "[SW]", 4) == 0 ? online_social.name + 4 : online_social.name;
            if (nx_platform_keyboard(suffix, prompt.c_str(), 12, typed,
                                     sizeof(typed)) == 1) {
                if (runtime_online_save_name(typed)) {
                    nx_restart_pending = true;
                    state.status.clear();
                } else {
                    state.status = "Could not save the settings.";
                }
            }
            break;
        }
        case DcpOptions::OnlineAction::AddFriend: {
            if (!online_social.enabled) break;
            char typed[32] = {};
            if (nx_platform_keyboard("", dcp::Tr("Friend code (XXXX-XXXX)"), 9, typed, sizeof(typed)) == 1 && typed[0]) {
                std::string code;
                for (const char* p = typed; *p; ++p)
                    code += char(std::toupper(static_cast<unsigned char>(*p)));
                runtime_online_social_add(code.c_str());
            }
            break;
        }
        case DcpOptions::OnlineAction::ToggleLobby:
            if (!runtime_online_save_lobby_visible(online_social.lobby_visible ? 0 : 1)) {
                state.status = "Could not save the settings.";
            }
            break;
        case DcpOptions::OnlineAction::RefreshLobby: runtime_online_lobby_refresh(); break;
        case DcpOptions::OnlineAction::LobbyRequest: runtime_online_lobby_request(online_rows[row.index].account.c_str()); break;
        case DcpOptions::OnlineAction::LobbyDecline: runtime_online_lobby_decline(online_rows[row.index].account.c_str()); break;
        case DcpOptions::OnlineAction::SendNote: {
            const DcpOptions::OnlineRow& friend_row = online_rows[row.index];
#ifdef __SWITCH__
            // The PC version has no notes: say so instead of taking a note nobody reads.
            if (friend_row.help.rfind("Windows", 0) == 0 || friend_row.help.rfind("Linux", 0) == 0 ||
                friend_row.help.rfind("Steam Deck", 0) == 0) {
                state.status = NxUiText("PC판 친구는 쪽지를 받을 수 없어요.", "Friends on the PC version cannot read notes.",
                                        "PC版のフレンドはメッセージを受け取れません。");
                break;
            }
#endif
            char typed[256] = {};
            if (nx_platform_keyboard("", WithName("Note to %s", friend_row.label).c_str(), 40, typed, sizeof(typed)) == 1 &&
                typed[0]) {
                state.status = runtime_note_send(friend_row.account.c_str(), friend_row.label.c_str(), typed)
                                   ? WithName("Note sent to %s.", friend_row.label)
                                   : std::string("Online play is not connected.");
            }
            break;
        }
        case DcpOptions::OnlineAction::Accept: runtime_online_social_accept(online_rows[row.index].account.c_str()); break;
        case DcpOptions::OnlineAction::Decline: runtime_online_social_decline(online_rows[row.index].account.c_str()); break;
#else
        default: break;
#endif
        case DcpOptions::OnlineAction::None: break;
        }
        break;
    }
}

void SelectPage(Page page) {
    state.page = page;
    state.status.clear();
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    if (page == Page::Friends) state.friend_section = FriendSection::Registered;
    if(page==Page::Trophies) { local_trophy_page=0; RefreshLocalTrophies(true); }
#endif
    state.row = 0;
    state.first = 0;
}

// The translated line with the player's name in place of its %s (never used as a format string).
std::string WithName(const char* english, const std::string& name) {
    std::string line = dcp::TrValue(english);
    const size_t at = line.find("%s");
    if (at != std::string::npos) line.replace(at, 2, name);
    return line;
}

bool footer_remove = false; // the selected row is a friend: the footer shows X Remove

// Returns true when the menu should close.
bool HandleInput(const CheatRows& cheats, const DcpOptions::PageList& pages, int page_index, int row_count) {
    const auto pressed = [](ImGuiKey key, bool repeat = false) { return ImGui::IsKeyPressed(key, repeat); };
    footer_remove = false;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    if (transfer_warning_open) {
        if (pressed(ImGuiKey_GamepadFaceRight) || pressed(ImGuiKey_GamepadFaceDown) ||
            pressed(ImGuiKey_Escape) || pressed(ImGuiKey_Enter) ||
            pressed(ImGuiKey_KeypadEnter) || pressed(ImGuiKey_Space))
            transfer_warning_open = false;
        return false;
    }
    LogShareStatus sharing{};
    log_share_status(&sharing);
    if (sharing.running) {
        if (pressed(ImGuiKey_GamepadFaceRight) || pressed(ImGuiKey_GamepadFaceDown) ||
            pressed(ImGuiKey_Escape) || pressed(ImGuiKey_Enter))
            log_share_stop();
        return false;
    }
    if (HandleSwitchLeaderboard()) return false;
    if (HandleGift()) return false;
#endif
    if (multiplayer_room_open) {
        if (pressed(ImGuiKey_GamepadFaceRight) || pressed(ImGuiKey_GamepadFaceDown) ||
            pressed(ImGuiKey_Escape) || pressed(ImGuiKey_Enter))
            multiplayer_room_open = false;
        return false;
    }
    if (rune_chart_open) {
        if (pressed(ImGuiKey_GamepadFaceRight) || pressed(ImGuiKey_GamepadFaceDown) || pressed(ImGuiKey_Escape) ||
            pressed(ImGuiKey_Enter))
            rune_chart_open = false;
        return false;
    }
#ifdef __SWITCH__
    if (manual_open >= 0) {
        // PS4NX: a Help page. Up and down turn to the previous or next item (the list follows); A or B closes it.
        const int count = int(std::size(kManual));
        const bool up = pressed(ImGuiKey_GamepadDpadUp, true) || pressed(ImGuiKey_GamepadLStickUp, true) ||
                        pressed(ImGuiKey_UpArrow, true) || pressed(ImGuiKey_GamepadDpadLeft, true) ||
                        pressed(ImGuiKey_LeftArrow, true);
        const bool down = pressed(ImGuiKey_GamepadDpadDown, true) || pressed(ImGuiKey_GamepadLStickDown, true) ||
                          pressed(ImGuiKey_DownArrow, true) || pressed(ImGuiKey_GamepadDpadRight, true) ||
                          pressed(ImGuiKey_RightArrow, true);
        if (up != down) {
            manual_open = std::clamp(manual_open + (down ? 1 : -1), 0, count - 1);
            if (state.page == Page::Help) state.row = manual_open;
        }
        if (pressed(ImGuiKey_GamepadFaceRight) || pressed(ImGuiKey_GamepadFaceDown) || pressed(ImGuiKey_Escape) ||
            pressed(ImGuiKey_Enter))
            manual_open = -1;
        return false;
    }
#endif
    if (credits_open) {
        if (pressed(ImGuiKey_GamepadFaceRight) || pressed(ImGuiKey_GamepadFaceDown) || pressed(ImGuiKey_Escape) ||
            pressed(ImGuiKey_Enter))
            credits_open = false;
        return false;
    }
    if (pressed(ImGuiKey_GamepadFaceRight)) {
        return true;
    }
    if (pressed(ImGuiKey_GamepadL1) || pressed(ImGuiKey_Q)) {
        SelectPage(pages.pages[size_t(dcp::menu::WrapIndex(page_index, int(pages.count), -1))]);
        return false;
    }
    if (pressed(ImGuiKey_GamepadR1) || pressed(ImGuiKey_E) || pressed(ImGuiKey_Tab)) {
        SelectPage(pages.pages[size_t(dcp::menu::WrapIndex(page_index, int(pages.count), 1))]);
        return false;
    }
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    if (HasSections(state.page)) {
        const bool prev=pressed(ImGuiKey_GamepadDpadLeft)||pressed(ImGuiKey_GamepadLStickLeft)||pressed(ImGuiKey_LeftArrow);
        const bool next=pressed(ImGuiKey_GamepadDpadRight)||pressed(ImGuiKey_GamepadLStickRight)||pressed(ImGuiKey_RightArrow);
        if (prev!=next) {
            SelectSection(dcp::menu::WrapIndex(SectionIndex(),SectionCount(),next?1:-1));
            return false;
        }
    }
    if(state.page==Page::Trophies) {
        RefreshLocalTrophies(false);
        const int pages_count=std::max(1,(int(local_trophies.size())+kLocalTrophiesPerPage-1)/kLocalTrophiesPerPage);
        const bool prev=pressed(ImGuiKey_GamepadDpadLeft,true)||pressed(ImGuiKey_GamepadLStickLeft,true)||pressed(ImGuiKey_LeftArrow,true);
        const bool next=pressed(ImGuiKey_GamepadDpadRight,true)||pressed(ImGuiKey_GamepadLStickRight,true)||pressed(ImGuiKey_RightArrow,true);
        local_trophy_page=std::clamp(local_trophy_page+int(next)-int(prev),0,pages_count-1);
        return false;
    }
#endif
    if (pressed(ImGuiKey_GamepadDpadUp, true) || pressed(ImGuiKey_GamepadLStickUp, true) || pressed(ImGuiKey_UpArrow, true)) {
        state.status.clear();
        state.row = dcp::menu::WrapIndex(state.row, row_count, -1);
    }
    if (pressed(ImGuiKey_GamepadDpadDown, true) || pressed(ImGuiKey_GamepadLStickDown, true) ||
        pressed(ImGuiKey_DownArrow, true)) {
        state.status.clear();
        state.row = dcp::menu::WrapIndex(state.row, row_count, 1);
    }
    const std::vector<RowRef> rows = RowsOf(state.page, cheats);
    if (rows.empty()) {
        return false;
    }
    const RowRef& row = rows[size_t(std::clamp(state.row, 0, int(rows.size()) - 1))];
    // PS4NX: X on a friend row removes the friend, after a second X on the same row.
    static std::string remove_armed;
    const bool removable = row.kind == Kind::Online && row.index < online_rows.size() && online_rows[row.index].removable;
    footer_remove = removable;
    if (!removable || online_rows[row.index].account != remove_armed) remove_armed.clear();
    if (removable && (pressed(ImGuiKey_GamepadFaceLeft) || pressed(ImGuiKey_Delete))) {
        const DcpOptions::OnlineRow& friend_row = online_rows[row.index];
        if (remove_armed == friend_row.account) {
            runtime_online_social_remove(friend_row.account.c_str());
            state.status = WithName("Removed %s from your friends.", friend_row.label);
            remove_armed.clear();
        } else {
            remove_armed = friend_row.account;
            state.status = WithName("Press X again to remove %s.", friend_row.label);
        }
        return false;
    }
#ifdef DCP_SWITCH_OPENGL_ONLY
    // PS4NX: X on a mod row deletes the mod (its folder in the mods folder), after a second X on the same row. The
    // running game keeps the mod files it loaded in memory, so the change shows after a restart.
    static std::string delete_armed;
    const bool deletable = row.kind == Kind::ModPack && row.index < ModPacks().size() &&
                           !ModPacks()[row.index].name.empty();
    const std::string pack_name = deletable ? ModPacks()[row.index].name : std::string();
    footer_remove = footer_remove || deletable;
    if (!deletable || pack_name != delete_armed) delete_armed.clear();
    if (deletable && (pressed(ImGuiKey_GamepadFaceLeft) || pressed(ImGuiKey_Delete))) {
        if (delete_armed == pack_name) {
            if (!dcp::mods::DeletePack(ModsDir(), pack_name)) {
                state.status = WithName("Could not delete %s.", ModName(pack_name));
            } else {
                std::vector<dcp::mods::Pack>& packs = ModPacks();
                packs.erase(packs.begin() + std::ptrdiff_t(row.index));
                dcp::mods::SavePacks(ModsDir(), packs);
                nx_restart_pending = true;
                state.status = WithName("Deleted %s. Applies after a restart.", ModName(pack_name));
            }
            delete_armed.clear();
        } else {
            delete_armed = pack_name;
            state.status = WithName("Press X again to delete %s.", ModName(pack_name));
        }
        return false;
    }
#endif
#ifndef DCP_SWITCH_OPENGL_ONLY
    if (pressed(ImGuiKey_GamepadDpadLeft, true) || pressed(ImGuiKey_GamepadLStickLeft, true) ||
        pressed(ImGuiKey_LeftArrow, true)) {
        Change(row, -1, cheats);
    }
    if (pressed(ImGuiKey_GamepadDpadRight, true) || pressed(ImGuiKey_GamepadLStickRight, true) ||
        pressed(ImGuiKey_RightArrow, true)) {
        Change(row, 1, cheats);
    }
#endif
    // Switch: only A changes a setting. Left/right on the D-pad or stick changed settings by accident while moving.
    if (pressed(ImGuiKey_GamepadFaceDown) || pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter) ||
        pressed(ImGuiKey_Space)) {
        Change(row, 0, cheats);
    }
    return false;
}

#ifdef DCP_SWITCH_OPENGL_ONLY
bool IsEnabledChoice(std::span<const DcpOptions::Choice> choices, const std::string& value) {
    if (value != "1") return false;
    const int index = DcpOptions::ChoiceIndex(choices, value);
    if (index < 0) return false;
    const std::string_view label{choices[size_t(index)].label};
    return label == "On" || label == "Shown";
}
#endif

#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
#include "dragon_menu.inl"
#include "switch_leaderboard.inl"
#include "switch_gift.inl"
#include "multiplayer_room.inl"

void RefreshLocalTrophies(bool force) {
    static std::chrono::steady_clock::time_point last{};
    const auto now=std::chrono::steady_clock::now();
    if(!force && now-last<std::chrono::milliseconds(500)) return;
    last=now;
    uint8_t ids[128]{};
    const unsigned n=std::min(128u,trophy_runtime_board_ids(ids));
    local_trophies.clear();
    for(unsigned i=0;i<n;++i) if(BoardTrophyById(ids[i])) local_trophies.push_back(ids[i]);
    std::sort(local_trophies.begin(),local_trophies.end());
    local_trophies.erase(std::unique(local_trophies.begin(),local_trophies.end()),local_trophies.end());
    local_trophy_page=std::clamp(local_trophy_page,0,std::max(0,(int(local_trophies.size())-1)/kLocalTrophiesPerPage));
}

void DrawLocalTrophies(float em,float height) {
    RefreshLocalTrophies(false);
    auto* draw=ImGui::GetWindowDrawList();
    auto* font=ImGui::GetFont();
    const ImVec2 at=ImGui::GetCursorScreenPos();
    const float w=ImGui::GetContentRegionAvail().x;
    const ImU32 colors[]={IM_COL32(225,225,225,255),IM_COL32(167,220,239,255),IM_COL32(233,196,93,255),IM_COL32(197,203,215,255),IM_COL32(199,140,94,255)};
    const char* grades[]={"트로피","플래티넘","골드","실버","브론즈"};
    int counts[5]{};
    for(int id:local_trophies) ++counts[BoardTrophyById(id)->grade];
    auto center=[&](float y,float size,ImU32 col,const std::string& t) {
        const float tw=font->CalcTextSizeA(size,FLT_MAX,0,t.c_str()).x;
        draw->AddText(font,size,{at.x+(w-tw)*.5f,y},col,t.c_str());
    };
    const unsigned count=unsigned(local_trophies.size());
    center(at.y+em*.12f,em*1.10f,kMenuIvory,"획득한 트로피   "+std::to_string(count)+" / "+std::to_string(kBoardTrophyCount)+"   ("+std::to_string(count*100/kBoardTrophyCount)+"%)");
    const float barx=at.x+w*.08f, barw=w*.84f, bary=at.y+em*1.45f;
    draw->AddRectFilled({barx,bary},{barx+barw,bary+em*.23f},IM_COL32(55,49,45,255),em*.10f);
    if(count) draw->AddRectFilled({barx,bary},{barx+barw*count/kBoardTrophyCount,bary+em*.23f},kMenuGold,em*.10f);
    const float cellw=(w-em*.6f)/4.f;
    for(int g=1;g<=4;++g) {
        std::string text=std::string(grades[g])+" "+std::to_string(counts[g]);
        const float tw=font->CalcTextSizeA(em*.80f,FLT_MAX,0,text.c_str()).x;
        draw->AddText(font,em*.80f,{at.x+em*.3f+cellw*(g-.5f)-tw*.5f,at.y+em*1.94f},colors[g],text.c_str());
    }
    // Three columns, two rows. Use the available height for original trophy art, not wide menu plates.
    const float gap=em*.40f, top=at.y+em*2.95f;
    const float tilew=(w-2.f*gap)/3.f;
    const float tileh=std::min(tilew,(height-em*4.05f-gap)*.5f);
    const int total_pages=std::max(1,(int(count)+kLocalTrophiesPerPage-1)/kLocalTrophiesPerPage);
    if(!count) center(top+std::max(em*.4f,(height-em*4.2f)*.4f),em,kMenuIvory,"아직 획득한 트로피가 없습니다.");
    for(int i=0;i<kLocalTrophiesPerPage;++i) {
        const int pos=local_trophy_page*kLocalTrophiesPerPage+i;
        if(pos>=int(count)) break;
        const int id=local_trophies[pos];
        const auto* entry=BoardTrophyById(id);
        const int in_row=std::min(3,int(count)-local_trophy_page*kLocalTrophiesPerPage-(i/3)*3);
        const float row_width=in_row*tilew+(in_row-1)*gap;
        const float x=at.x+(w-row_width)*.5f+(i%3)*(tilew+gap), y=top+(i/3)*(tileh+gap);
        const ImU32 tint=colors[entry->grade];
        draw->AddRectFilled({x,y},{x+tilew,y+tileh},IM_COL32(24,21,22,242),em*.35f);
        draw->AddRect({x+1,y+1},{x+tilew-1,y+tileh-1},tint,em*.35f,0,1.4f);
        const float gradeSize=em*.78f, nameSizeMax=em*1.02f;
        const float gradeY=y+tileh-gradeSize-em*.20f;
        const float nameY=gradeY-em*1.15f;
        const float side=std::max(1.f,std::min(tilew-em*.65f,nameY-y-em*.42f));
        const float ix=x+(tilew-side)*.5f, iy=y+em*.20f;
        if(auto* icon=BoardTrophyIcon(id)) {
            const float fit=side/std::max(icon->Width,icon->Height);
            const float iw=icon->Width*fit, ih=icon->Height*fit;
            draw->AddImage(icon->GetTexRef(),{ix+(side-iw)*.5f,iy+(side-ih)*.5f},{ix+(side+iw)*.5f,iy+(side+ih)*.5f});
        } else {
            const float cx=ix+side*.5f, cy=iy+side*.43f, q=side/72.f;
            draw->AddQuadFilled({cx-15*q,cy-15*q},{cx+15*q,cy-15*q},{cx+8*q,cy+10*q},{cx-8*q,cy+10*q},tint);
            draw->AddCircle({cx-15*q,cy-7*q},9*q,tint,16,2*q);
            draw->AddCircle({cx+15*q,cy-7*q},9*q,tint,16,2*q);
            draw->AddRectFilled({cx-3*q,cy+8*q},{cx+3*q,cy+23*q},tint);
            draw->AddRectFilled({cx-13*q,cy+22*q},{cx+13*q,cy+27*q},tint,2*q);
        }
        const float avail=std::max(1.f,tilew-em*.45f);
        float nameSize=nameSizeMax;
        while(nameSize>em*.65f && font->CalcTextSizeA(nameSize,FLT_MAX,0,entry->name).x>avail) nameSize-=em*.04f;
        const float nameWidth=font->CalcTextSizeA(nameSize,FLT_MAX,0,entry->name).x;
        const ImVec4 clip(x+em*.14f,nameY,x+tilew-em*.14f,gradeY);
        draw->AddText(font,nameSize,{x+(tilew-nameWidth)*.5f,nameY},kMenuIvory,entry->name,nullptr,0,&clip);
        const float gradeWidth=font->CalcTextSizeA(gradeSize,FLT_MAX,0,grades[entry->grade]).x;
        draw->AddText(font,gradeSize,{x+(tilew-gradeWidth)*.5f,gradeY},tint,grades[entry->grade]);
    }
    center(at.y+height-em*.93f,em*.78f,kMenuIvory,std::to_string(local_trophy_page+1)+" / "+std::to_string(total_pages));
    ImGui::Dummy({w,height});
}
#endif

void DrawTabs(const DcpOptions::PageList& pages, int page_index, const ImVec4& accent, float em) {
#ifdef DCP_SWITCH_OPENGL_ONLY
    ImGui::TextColored(kDim, "%s L", kArrowLeft);
#else
    ImGui::TextColored(kDim, "%s[LB]", kArrowLeft);
#endif
    for (size_t i = 0; i < pages.count; ++i) {
        ImGui::SameLine(0.0f, em * 0.9f);
        const bool selected = int(i) == page_index;
        const char* name = dcp::Tr(DcpOptions::PageName(pages.pages[i]));
        ImGui::PushStyleColor(ImGuiCol_Text, selected ? accent : kDim);
        ImGui::PushID(int(i));
        if (ImGui::Selectable(name, false, ImGuiSelectableFlags_None, ImGui::CalcTextSize(name)) && !selected) {
            SelectPage(pages.pages[i]);
        }
        if (selected) {
            const ImVec2 min = ImGui::GetItemRectMin();
            const ImVec2 max = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddLine(ImVec2(min.x, max.y + 2.0f), ImVec2(max.x, max.y + 2.0f),
                                                ImGui::GetColorU32(accent), 2.0f);
        }
        ImGui::PopID();
        ImGui::PopStyleColor();
    }
    ImGui::SameLine(0.0f, em * 0.9f);
#ifdef DCP_SWITCH_OPENGL_ONLY
    ImGui::TextColored(kDim, "R %s", kArrowRight);
#else
    ImGui::TextColored(kDim, "[RB]%s", kArrowRight);
#endif
}

void DrawRows(const std::vector<RowRef>& rows, int visible, const CheatRows& cheats, const ImVec4& accent,
              const ImVec4& focus, float em, float illustrated_height=0.f) {
    const float height = illustrated_height>0 ? illustrated_height : RowHeight(em);
    const float pad = em * 0.5f;
    float label_pad = pad;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    const bool ornate = !state.chat_only;
    if (ornate) label_pad += em * 2.1f;
#endif
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    const int last = std::min(state.first + visible, int(rows.size()));
    for (int i = state.first; i < last; ++i) {
        const RowRef& row = rows[size_t(i)];
        ImGui::PushID(i);
        const bool clicked = ImGui::Selectable("##row", false, ImGuiSelectableFlags_None, ImVec2(0.0f, height));
        if (ImGui::IsItemHovered() && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
            state.row = i;
        }
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        const bool selected = i == state.row;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (ornate) {
            const float cy = (min.y + max.y) * 0.5f;
            if (selected) MenuPlate(draw, {min.x + 2, min.y + 1}, {max.x - 2, max.y - 1});
            else draw->AddLine({min.x + em, max.y}, {max.x - em, max.y}, kMenuRule);
            if (row.kind==Kind::Leaderboard)
                DrawBoardIcon(draw,int(row.index),min.x+em*1.55f,cy,em);
            else DrawMenuIcon(draw, IconForRow(row), {min.x + em * 1.55f, cy}, em * 0.5f);
        } else
#endif
        if (selected) {
            draw->AddRectFilled(min, max, ImGui::GetColorU32(focus), 3.0f);
        }
        const float y = min.y + (height - ImGui::GetFontSize()) * 0.5f;
        std::string value;
        bool prompt_if_idle = false;
        bool lit = selected;
        bool warn = false;
        const ImVec4* tint = nullptr; // PS4NX: Done in blue, Update ready in green
        bool steppable = false;
        const std::string label = Label(row, cheats);
        bool restart_hint = false;
        switch (row.kind) {
        case Kind::Setting: {
            const DcpOptions::Setting& setting = DcpOptions::kSettings[row.index];
            const std::string shown = Model().Shown(DcpOptions::Id(row.index));
#ifdef DCP_SWITCH_OPENGL_ONLY
            lit = lit || IsEnabledChoice(setting.choices, shown);
#endif
            value = DcpOptions::ChoiceIndex(setting, shown) >= 0 ? FormatSettingValue(setting.choices, shown) : shown;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
            // PS4NX: handheld draws at 720p whatever is stored, so the row shows what this screen really gets.
            if (setting.id == DcpOptions::Id::RenderResolution && nx_platform_handheld()) {
                value = dcp::Tr("720p (handheld)");
                warn = shown == "native";
            }
#endif
            steppable = true;
            if (setting.apply == DcpOptions::Apply::Restart) {
                restart_hint = true;
            }
            break;
        }
#ifdef DCP_SWITCH_OPENGL_ONLY
        case Kind::NxSetting: {
            const DcpOptions::NxSetting& setting = DcpOptions::kNxSettings[row.index];
            const std::string shown = NxShown(setting);
            value = FormatSettingValue(setting.choices, shown);
            lit = lit || IsEnabledChoice(setting.choices, shown);
            steppable = true;
            if (setting.apply == DcpOptions::Apply::Restart) {
                restart_hint = true;
            }
            break;
        }
#endif
        case Kind::Cheat: {
            const CheatRowView view = cheats.view(row.index);
            value = view.state ? dcp::Tr(view.state) : "";
            lit = view.lit;
            break;
        }
        case Kind::Info: value = Hotkeys()[row.index].value; break;
#ifdef __SWITCH__
        case Kind::Manual: value = ""; break; // PS4NX: the Help rows read as a list, without a value on the right
#endif
        case Kind::Leaderboard:
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
#endif
            prompt_if_idle = true;
            break;
        case Kind::Restart: prompt_if_idle = true; lit = selected; break;
        case Kind::Chat:
            if (row.index == 0 || row.index == kChatOpenRow) {
                prompt_if_idle = true;
                lit = selected;
            }
            break;
        case Kind::RuneChart:
        case Kind::MultiplayerRoom:
        case Kind::Gift:
        case Kind::Credits:
            prompt_if_idle = true;
            lit = selected;
            break;
        case Kind::DeleteLogs:
            prompt_if_idle = true;
            lit = selected;
            if (DeleteLogsArmed()) {
                value = dcp::Tr("A again: delete");
                warn = true;
                lit = true;
            }
            break;
        case Kind::Prompts:
            value = dcp::Tr(CurrentPrompts() == "switch" ? "Switch" : "PlayStation");
            lit = selected;
            break;
        case Kind::UiLanguage: {
            const std::string now = CurrentUiLanguage();
            value = kUiLanguages[0].name;
            for (const GameLanguageChoice& choice : kUiLanguages)
                if (now == choice.key) value = choice.name;
            lit = selected;
            break;
        }
        case Kind::GameLanguage: {
            const std::string now = CurrentGameLanguage();
            value = kGameLanguages[0].name;
            for (const GameLanguageChoice& choice : kGameLanguages)
                if (now == choice.key) value = choice.name;
            lit = selected;
            break;
        }
        case Kind::RoomPin: {
            const char* pin = std::getenv("DCP_ROOM_PIN");
            if (pin && std::strlen(pin) == 4) {
                value = pin;
                tint = &kReadyGreen;
            } else {
                value = dcp::Tr("Off");
            }
            lit = selected;
            break;
        }
        case Kind::LogShare: {
            prompt_if_idle = true;
            lit = selected;
#ifdef __SWITCH__
            LogShareStatus st;
            log_share_status(&st);
            if (st.running && st.mode == (row.index == 2 ? LOG_SHARE_SAVES : row.index ? LOG_SHARE_MODS : LOG_SHARE_LOGS)) {
                value = dcp::Tr(row.index ? "Receiving" : "Sending");
                tint = &kReadyGreen;
            }
#endif
            break;
        }
        case Kind::LogRecording: {
            const char* saved = std::getenv("DCP_LOG_RECORDING");
            const bool on = saved && std::strcmp(saved, "1") == 0;
            value = dcp::Tr(on ? "On" : "Off");
            lit = on;
            restart_hint = true;
            break;
        }
        case Kind::GraphicsRecovery:
            prompt_if_idle = true;
            lit = selected;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
            switch (dcp_graphics_recovery_status()) {
            case 1: case 2: value = dcp::Tr("Optimizing graphics memory"); lit = true; break;
            case 3: value = dcp::Tr("Graphics cleanup complete"); tint = &kDoneBlue; break;
            default: break;
            }
#endif
            break;
        case Kind::TexPrep: {
            prompt_if_idle = true;
            lit = selected;
#ifdef __SWITCH__
            int done = 0, total = 0, found = 0;
            switch (texhalf_prebuild_poll(&done, &total, &found)) {
            case TEXHALF_RUNNING:
                value = total ? std::to_string(done * 100 / total) + "% (" + std::to_string(found) + ")"
                              : std::string(dcp::Tr("Checking..."));
                lit = true;
                break;
            case TEXHALF_DONE: value = std::string(texhalf_prebuild_nothing_new() ? NxUiText("이미 완료", "Already done", "準備済み") : dcp::Tr("Done")) + " (" + std::to_string(found) + ")"; tint = &kDoneBlue; break;
            case TEXHALF_FAILED: value = dcp::Tr("Failed"); warn = true; break;
            default: break;
            }
#endif
            break;
        }
#ifdef DCP_SWITCH_OPENGL_ONLY
        case Kind::Update: {
            int pct = 0;
            self_update_quiet_check(ps4nx_build_tag); // once per session: Done when already current
            const int st = self_update_poll(&pct, nullptr, 0,row.index);
            switch (st) {
            case SELF_UPDATE_CHECKING: value = dcp::Tr("Checking..."); break;
            case SELF_UPDATE_DOWNLOADING: value = std::string(dcp::Tr("Downloading")) + " " + std::to_string(pct) + "%"; break;
            case SELF_UPDATE_UP_TO_DATE: value = dcp::Tr("Done"); tint = &kDoneBlue; break;
            case SELF_UPDATE_AVAILABLE: value = dcp::Tr("Update ready"); tint = &kReadyGreen; break;
            case SELF_UPDATE_DONE: value = dcp::Tr("Updated - restart"); lit = true; break;
            case SELF_UPDATE_FAILED: value = dcp::Tr("Failed"); warn = true; break;
            case SELF_UPDATE_NOT_INSTALLED: value = dcp::Tr("Not available"); warn = true; break;
            default: prompt_if_idle = true; lit = selected; break;
            }
            break;
        }
        case Kind::ModPack:
            if (row.index < ModPacks().size()) {
                value = dcp::Tr(ModPacks()[row.index].enabled ? "On" : "Off");
                lit = ModPacks()[row.index].enabled;
                restart_hint = true;
            }
            break;
        case Kind::OnlineMods: {
            dcp::online_mods::Load(ModsDir(), false); // once per session, when the Mods tab is first shown
            std::string folder;
            if (dcp::online_mods::TakeInstalled(&folder)) {
                ModPacks(true);
                nx_restart_pending = true;
                state.status = WithName("Installed %s. Restart the game, then run Prepare big textures.", ModName(folder));
            }
            std::vector<dcp::online_mods::Item> items;
            switch (dcp::online_mods::List(&items, nullptr)) {
            case dcp::online_mods::ListState::Loading: value = dcp::Tr("Checking..."); break;
            case dcp::online_mods::ListState::Failed: value = dcp::Tr("Failed"); warn = true; break;
            case dcp::online_mods::ListState::Ready: value = std::to_string(items.size()); lit = selected; break;
            default: prompt_if_idle = true; lit = selected; break;
            }
            break;
        }
        case Kind::OnlineMod: {
            const std::vector<dcp::online_mods::Item> items = OnlineModItems();
            if (row.index >= items.size()) break;
            int pct = 0;
            switch (OnlineModState(items[row.index], &pct, nullptr)) {
            case dcp::online_mods::ItemState::Get: value = dcp::Tr("Download"); tint = &kReadyGreen; break;
            case dcp::online_mods::ItemState::Update: value = dcp::Tr("Update ready"); tint = &kReadyGreen; break;
            case dcp::online_mods::ItemState::Installed: value = dcp::Tr("Installed"); tint = &kDoneBlue; break;
            case dcp::online_mods::ItemState::Downloading: value = std::string(dcp::Tr("Downloading")) + " " + std::to_string(pct) + "%"; lit = true; break;
            case dcp::online_mods::ItemState::Installing: value = dcp::Tr("Installing"); lit = true; break;
            case dcp::online_mods::ItemState::Failed: value = dcp::Tr("Failed"); warn = true; break;
            }
            break;
        }
#else
        case Kind::Update: break;
        case Kind::ModPack: break;
        case Kind::OnlineMods: break;
        case Kind::OnlineMod: break;
#endif
        case Kind::Online: {
            const DcpOptions::OnlineRow& online = online_rows[row.index];
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
            if (online.value == "Press A") prompt_if_idle = true;
            else
#endif
            value = TranslateOnlineValue(online.value);
            lit = online.lit;
            warn = online.warn;
            break;
        }
        }
        const bool show_prompt = prompt_if_idle && value.empty();
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        const float badge_radius = em * 0.54f;
        const bool pill = illustrated_height>0 && (value==dcp::Tr("On") || value==dcp::Tr("Off"));
        const float value_w = pill ? em*4.5f : show_prompt ? 2.0f * badge_radius : ImGui::CalcTextSize(value.c_str()).x;
#else
        if (show_prompt) value = PressA();
        const float value_w = ImGui::CalcTextSize(value.c_str()).x;
#endif
        float value_end = max.x - pad;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (ornate) {
            value_end -= em;
            if (steppable) {
                draw->AddText({value_end + em*0.25f, y}, kMenuGold, kArrowRight);
                draw->AddText({value_end - value_w - em*0.65f, y}, kMenuGold, kArrowLeft);
            }
        }
#endif
        const float label_x = min.x + label_pad;
        float value_floor = min.x;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (ornate && (show_prompt || !value.empty())) value_floor = std::min(max.x - pad, label_x + (max.x-label_x)*0.46f);
#endif
        const float value_left = std::max(value_floor, value_end-value_w);
        draw->PushClipRect({min.x,min.y},{value.empty() && !show_prompt ? max.x : value_left-em,max.y},true);
        const float label_w = ImGui::CalcTextSize(label.c_str()).x;
        const char* suffix = restart_hint ? dcp::Tr("(restart)") : "";
        const float suffix_w = restart_hint ? em*.5f+ImGui::CalcTextSize(suffix).x : 0.f;
        const float label_room = std::max(1.f,(value.empty() && !show_prompt ? max.x-pad : value_left-em)-label_x);
        const float label_fit = illustrated_height>0 ? std::min(1.f,label_room/std::max(1.f,label_w+suffix_w)) : 1.f;
        const float label_y = min.y+(height-ImGui::GetFontSize()*label_fit)*.5f;
        draw->AddText(ImGui::GetFont(),ImGui::GetFontSize()*label_fit,{label_x,label_y},ImGui::GetColorU32(ImGuiCol_Text),label.c_str());
        if (restart_hint)
            draw->AddText(ImGui::GetFont(),ImGui::GetFontSize()*label_fit,{label_x+(label_w+em*.5f)*label_fit,label_y},ImGui::GetColorU32(kDim),suffix);
        draw->PopClipRect();
        draw->PushClipRect({value_floor,min.y},{max.x,max.y},true);
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (pill) {
            const bool on=value==dcp::Tr("On");
            const float h=std::min(em*1.4f,height*.78f), cy=(min.y+max.y)*.5f;
            const ImU32 color=on ? kMenuGold : IM_COL32(178,166,151,255);
            draw->AddRectFilled({value_left,cy-h*.5f},{value_left+value_w,cy+h*.5f},
                                on ? IM_COL32(80,50,20,255) : IM_COL32(50,44,41,255),h*.5f);
            draw->AddRect({value_left,cy-h*.5f},{value_left+value_w,cy+h*.5f},color,h*.5f);
            draw->AddText({value_left+h*.42f,y},color,on ? "ON" : "OFF");
            draw->AddCircleFilled({value_left+value_w-h*.53f,cy},h*.33f,color,20);
        } else if (show_prompt) {
            DrawAButton(draw, {value_left + badge_radius, (min.y + max.y) * 0.5f}, badge_radius,
                        selected ? kMenuIvory : kMenuGold);
        } else
#endif
        draw->AddText(ImVec2(value_left, y), ImGui::GetColorU32(tint ? *tint : warn ? kWarn : lit ? accent : kDim),
                      value.c_str());
        draw->PopClipRect();
        ImGui::PopID();
        if (clicked) {
            state.row = i;
            const float x = io.MousePos.x;
#ifdef DCP_SWITCH_OPENGL_ONLY
            const int direction = 0; // a touch cycles like A
            (void)steppable;
#else
            const int direction = !steppable ? 0
                                  : x >= max.x - pad - value_w && x < max.x - pad - value_w * 0.5f ? -1
                                  : x >= max.x - pad - value_w * 0.5f                                ? 1
                                                                                                     : 0;
#endif
            Change(row, direction, cheats);
        }
    }
    if (int(rows.size()) > visible) {
        const float spacing = ImGui::GetStyle().ItemSpacing.y;
        const float total = float(visible) * height + float(visible - 1) * spacing;
        const float x = origin.x + width + em * 0.3f;
        const float thumb = total * float(visible) / float(rows.size());
        const float offset = (total - thumb) * float(state.first) / float(int(rows.size()) - visible);
        draw->AddRectFilled(ImVec2(x, origin.y), ImVec2(x + 3.0f, origin.y + total), ImGui::GetColorU32(ImVec4(1, 1, 1, 0.12f)));
        draw->AddRectFilled(ImVec2(x, origin.y + offset), ImVec2(x + 3.0f, origin.y + offset + thumb),
                            ImGui::GetColorU32(accent));
    }
}

// Draws into the space reserved for `capacity` and pads out the rest, so what follows starts at the same Y whatever
// the page or the row is.
void ReserveSpace(float capacity, float used) {
    if (capacity > used) {
        ImGui::Dummy(ImVec2(0.0f, capacity - used));
    }
}

void DrawWrapped(const std::string& text, float capacity) {
    const float start_y = ImGui::GetCursorPosY();
    if (!text.empty()) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float line = ImGui::GetTextLineHeight() * kHelpLineFactor;
        const float lead = (line - ImGui::GetTextLineHeight()) * 0.5f;
        ImVec2 at = ImGui::GetCursorScreenPos();
        const ImU32 shadow = ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.85f));
        const ImU32 color = ImGui::GetColorU32(kHelpText);
        const float outline = std::max(1.0f, ImGui::GetTextLineHeight() / 18.0f);
        const auto lines = WrapLines(text, ImGui::GetContentRegionAvail().x);
        for (const std::string& piece : lines) {
            const ImVec2 p(at.x, at.y + lead);
            draw->AddText(ImVec2(p.x + outline, p.y + outline), shadow, piece.c_str());
            draw->AddText(ImVec2(p.x - outline * 0.5f, p.y + outline), shadow, piece.c_str());
            draw->AddText(p, color, piece.c_str());
            at.y += line;
        }
        ImGui::Dummy(ImVec2(0.0f, float(lines.size()) * line));
    }
    ReserveSpace(capacity, ImGui::GetCursorPosY() - start_y);
}

#ifdef __SWITCH__
// PS4NX: the Options window framed like the game's own menus: a dark bronze band between gold rails, a jewelled boss
// at each corner with gold scrolls running along the edges, a crest at the middle of the top and bottom edges and a
// small stud at the middle of each side. Drawn over the window's edge, outside its clip.
void FrameBoss(ImDrawList* dl, ImVec2 c, float s, ImU32 jewel) {
    const ImU32 dark = IM_COL32(34, 20, 10, 255), gold = IM_COL32(226, 182, 98, 255), pale = IM_COL32(255, 236, 178, 255);
    const auto diamond = [&](float r, ImU32 col) {
        dl->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), col);
    };
    diamond(s * 1.12f, IM_COL32(0, 0, 0, 110));
    diamond(s, gold);
    diamond(s * 0.80f, dark);
    diamond(s * 0.66f, IM_COL32(150, 106, 52, 255));
    dl->AddCircleFilled(c, s * 0.40f, IM_COL32(20, 8, 6, 255));
    dl->AddCircleFilled(c, s * 0.33f, jewel);
    dl->AddCircleFilled(ImVec2(c.x - s * 0.11f, c.y - s * 0.12f), s * 0.11f, IM_COL32(255, 255, 255, 170));
    dl->AddQuad(ImVec2(c.x, c.y - s), ImVec2(c.x + s, c.y), ImVec2(c.x, c.y + s), ImVec2(c.x - s, c.y), pale, 1.2f);
}

// A gold scroll from `from` along `dir` (unit, along the edge) curling towards `in` (unit, into the window).
void FrameScroll(ImDrawList* dl, ImVec2 from, ImVec2 dir, ImVec2 in, float len, float w) {
    const ImU32 gold = IM_COL32(226, 182, 98, 255), shade = IM_COL32(20, 10, 4, 200);
    const auto at = [&](float u, float v) { // the curl stays shallow, inside the window's padding
        v *= 0.45f;
        return ImVec2(from.x + dir.x * u + in.x * v, from.y + dir.y * u + in.y * v);
    };
    for (int pass = 0; pass < 2; ++pass) {
        const ImU32 col = pass ? gold : shade;
        const float th = pass ? w : w + 2.0f, off = pass ? 0.0f : 1.0f;
        const auto p = [&](float u, float v) { ImVec2 q = at(u, v); return ImVec2(q.x + off, q.y + off); };
        dl->AddBezierCubic(p(0, 0), p(len * 0.35f, len * 0.02f), p(len * 0.70f, len * 0.30f), p(len * 0.62f, len * 0.42f), col, th);
        dl->AddBezierCubic(p(len * 0.62f, len * 0.42f), p(len * 0.55f, len * 0.52f), p(len * 0.42f, len * 0.40f), p(len * 0.50f, len * 0.30f), col, th * 0.85f);
        dl->AddCircleFilled(p(len * 0.50f, len * 0.30f), th * 1.1f, col);
        dl->AddBezierCubic(p(len * 0.20f, len * 0.01f), p(len * 0.55f, len * -0.02f), p(len * 0.85f, len * 0.06f), p(len * 1.0f, len * 0.0f), col, th * 0.7f);
        dl->AddCircleFilled(p(len * 1.0f, 0.0f), th * 0.9f, col);
    }
}

void DrawGameFrame(ImVec2 a, ImVec2 b, float em) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRectFullScreen();
    const float t = std::max(5.0f, em * 0.34f); // the band
    const ImU32 dark = IM_COL32(34, 20, 10, 255), bronze = IM_COL32(96, 62, 28, 255), gold = IM_COL32(226, 182, 98, 255),
                deep_gold = IM_COL32(150, 108, 54, 255);
    const ImVec2 o0(a.x - t * 0.5f, a.y - t * 0.5f), o1(b.x + t * 0.5f, b.y + t * 0.5f);
    dl->AddRect(ImVec2(o0.x - 3.0f, o0.y - 3.0f), ImVec2(o1.x + 3.0f, o1.y + 5.0f), IM_COL32(0, 0, 0, 120), 0.0f, 0, 6.0f);
    dl->AddRect(a, b, dark, 0.0f, 0, t);
    dl->AddRect(ImVec2(a.x + 1.0f, a.y + 1.0f), ImVec2(b.x - 1.0f, b.y - 1.0f), bronze, 0.0f, 0, t * 0.45f);
    dl->AddRect(o0, o1, gold, 0.0f, 0, 2.0f);                                                   // outer rail
    dl->AddRect(ImVec2(a.x + t * 0.5f, a.y + t * 0.5f), ImVec2(b.x - t * 0.5f, b.y - t * 0.5f), gold, 0.0f, 0, 1.4f); // inner rail
    dl->AddRect(ImVec2(a.x + t * 0.5f + 4.0f, a.y + t * 0.5f + 4.0f), ImVec2(b.x - t * 0.5f - 4.0f, b.y - t * 0.5f - 4.0f),
                IM_COL32(150, 108, 54, 120), 0.0f, 0, 1.0f);
    // rivets along the band
    const float step = em * 2.4f;
    for (float x = a.x + em * 3.0f; x < b.x - em * 2.6f; x += step) {
        dl->AddCircleFilled(ImVec2(x, a.y), t * 0.16f, deep_gold);
        dl->AddCircleFilled(ImVec2(x, b.y), t * 0.16f, deep_gold);
    }
    for (float y = a.y + em * 3.0f; y < b.y - em * 2.6f; y += step) {
        dl->AddCircleFilled(ImVec2(a.x, y), t * 0.16f, deep_gold);
        dl->AddCircleFilled(ImVec2(b.x, y), t * 0.16f, deep_gold);
    }
    // corners: scrolls first, the boss over them
    const float s = em * 0.95f, len = em * 3.2f, w = std::max(1.6f, em * 0.09f);
    const ImVec2 corners[4] = {a, ImVec2(b.x, a.y), ImVec2(a.x, b.y), b};
    const float sx[4] = {1, -1, 1, -1}, sy[4] = {1, 1, -1, -1};
    for (int k = 0; k < 4; ++k) {
        const ImVec2 c = corners[k];
        FrameScroll(dl, ImVec2(c.x + sx[k] * s * 0.7f, c.y), ImVec2(sx[k], 0), ImVec2(0, sy[k]), len, w);
        FrameScroll(dl, ImVec2(c.x, c.y + sy[k] * s * 0.7f), ImVec2(0, sy[k]), ImVec2(sx[k], 0), len, w);
        FrameBoss(dl, c, s, IM_COL32(176, 28, 40, 255));
    }
    // crests at the middle of the top and bottom, studs at the middle of the sides
    const float mx = (a.x + b.x) * 0.5f, my = (a.y + b.y) * 0.5f;
    for (int k = 0; k < 2; ++k) {
        const float y = k ? b.y : a.y, in = k ? -1.0f : 1.0f;
        FrameScroll(dl, ImVec2(mx + s * 0.8f, y), ImVec2(1, 0), ImVec2(0, in), len * 0.8f, w);
        FrameScroll(dl, ImVec2(mx - s * 0.8f, y), ImVec2(-1, 0), ImVec2(0, in), len * 0.8f, w);
        FrameBoss(dl, ImVec2(mx, y), s * 0.85f, IM_COL32(120, 60, 200, 255));
    }
    FrameBoss(dl, ImVec2(a.x, my), s * 0.55f, IM_COL32(176, 28, 40, 255));
    FrameBoss(dl, ImVec2(b.x, my), s * 0.55f, IM_COL32(176, 28, 40, 255));
    dl->PopClipRect();
}

#ifdef DCP_SWITCH_OPENGL_ONLY
// Optional, lossless artwork from the title's own SD data directory. Missing or invalid artwork falls back
// to the original game frame. The approved atlas is 1119x630 RGBA; bound its input before libpng allocates.


bool ReadDragonOverride(DcpPng::Image& image) {
    const auto path = std::filesystem::path(nx_platform_root()) / "dragon_frame.png";
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return false;
    const std::streamoff n = file.tellg();
    if (n < 33 || n > 2 * 1024 * 1024) return false;
    std::vector<unsigned char> data(static_cast<size_t>(n));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(n))) return false;
    constexpr unsigned char signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (std::memcmp(data.data(), signature, sizeof(signature)) != 0 ||
        std::memcmp(data.data() + 12, "IHDR", 4) != 0) return false;
    const auto be32 = [&](size_t p) {
        return (uint32_t(data[p]) << 24) | (uint32_t(data[p + 1]) << 16) |
               (uint32_t(data[p + 2]) << 8) | uint32_t(data[p + 3]);
    };
    if (be32(16) != 1119u || be32(20) != 630u) return false;
    if (!DcpPng::DecodeRgba(data.data(), data.size(), image) ||
        image.width != 1119 || image.height != 630) return false;
    return true;
}

ImTextureData* DragonFrameTexture() {
    static ImTextureData* texture = nullptr;
    static bool attempted = false;
    if (attempted) return texture;
    attempted = true;
    DcpPng::Image image;
    if (!ReadDragonOverride(image) &&
        !DcpPng::DecodeRgba(dcp_menu_dragon, size_t(dcp_menu_dragon_end-dcp_menu_dragon), image)) return nullptr;
    texture = IM_NEW(ImTextureData)();
    texture->Create(ImTextureFormat_RGBA32, image.width, image.height);
    std::memcpy(texture->GetPixels(), image.rgba.data(), image.rgba.size());
    ImGui::RegisterUserTexture(texture);
    return texture;
}

// Nine-slice the actual dragon artwork: the heads and curled tails keep their original proportions,
// the middle rail/dragon body follows the current menu height. Only the safe border area is drawn.
void DrawDragonGameFrame(ImVec2 a, ImVec2 b, float em, ImTextureData* texture) {
    if (!texture) {
        DrawGameFrame(a, b, em);
        return;
    }
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float s = std::min({(a.x - 2.0f) / 135.0f, (screen.x - b.x - 2.0f) / 135.0f,
                             (a.y - 2.0f) / 145.0f, (screen.y - b.y - 2.0f) / 82.0f,
                             (b.x - a.x) / 270.0f, (b.y - a.y) / 100.0f,
                             screen.y / 720.0f});
    if (s < 0.16f) {
        DrawGameFrame(a, b, em);
        return;
    }
    constexpr float sw = 1119.0f, sh = 630.0f;
    constexpr float u[4] = {0.0f, 260.0f / sw, 860.0f / sw, 1.0f};
    constexpr float v[4] = {0.0f, 185.0f / sh, 510.0f / sh, 1.0f};
    const float x[4] = {a.x - 135.0f * s, a.x + 125.0f * s,
                        b.x - 124.0f * s, b.x + 135.0f * s};
    const float y[4] = {a.y - 145.0f * s, a.y + 40.0f * s,
                        b.y - 38.0f * s, b.y + 82.0f * s};
    // Leave the title, tab labels, values and help text unobscured. The old menu's padding is em by 0.8em.
    const float inset_x = std::min(em * 0.64f, (b.x - a.x) * 0.10f);
    const float inset_y = std::min(em * 0.50f, (b.y - a.y) * 0.10f);
    const float inner_l = a.x + inset_x, inner_r = b.x - inset_x;
    const float inner_t = a.y + inset_y, inner_b = b.y - inset_y;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRectFullScreen();
    const auto strip = [&](ImVec2 lo, ImVec2 hi) {
        if (hi.x <= lo.x || hi.y <= lo.y) return;
        dl->PushClipRect(lo, hi, true);
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                if (row == 1 && col == 1) continue; // the empty central opening
                if (x[col + 1] <= lo.x || x[col] >= hi.x ||
                    y[row + 1] <= lo.y || y[row] >= hi.y) continue;
                dl->AddImage(texture->GetTexRef(), ImVec2(x[col], y[row]),
                             ImVec2(x[col + 1], y[row + 1]), ImVec2(u[col], v[row]),
                             ImVec2(u[col + 1], v[row + 1]));
            }
        }
        dl->PopClipRect();
    };
    strip(ImVec2(0.0f, 0.0f), ImVec2(screen.x, inner_t));
    strip(ImVec2(0.0f, inner_b), screen);
    strip(ImVec2(0.0f, inner_t), ImVec2(inner_l, inner_b));
    strip(ImVec2(inner_r, inner_t), ImVec2(screen.x, inner_b));
    dl->PopClipRect();
}
#endif
#endif

void DrawFooter(const ImVec4& accent, float line) {
    const float start_y = ImGui::GetCursorPosY();
#if !defined(__SWITCH__) || !defined(DCP_SWITCH_OPENGL_ONLY)
    if (Model().RestartPending() || nx_restart_pending) {
        ImGui::TextColored(accent, "%s", dcp::Tr(DcpOptions::kRestartNote));
    }
#endif
    if (!state.status.empty()) {
        ImGui::TextColored(accent, "%s", dcp::Tr(state.status).c_str());
    }
    ReserveSpace(line * kFooterOptionalLines, ImGui::GetCursorPosY() - start_y);
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    if (!state.chat_only) {
        DrawGoldFooter(line);
        return;
    }
#endif
#ifdef DCP_SWITCH_OPENGL_ONLY
    const std::string hints = std::string(dcp::Tr("D-pad  Select")) + "     A  " + dcp::Tr("Change") +
                              (footer_remove ? std::string("     X  ") + dcp::Tr("Remove") : std::string()) + "     L  R  " +
                              dcp::Tr("Page") + "     B  " + dcp::Tr("Back");
#else
    const std::string hints = std::string(dcp::Tr("D-pad / Arrows  Select")) + "     " + kArrowLeft + " " +
                              kArrowRight + " / A  " + dcp::Tr("Change") + "     [LB] [RB] / Q E  " +
                              dcp::Tr("Page") + "     B / Esc  " + dcp::Tr("Back");
#endif
    ImGui::TextColored(kDim, "%s", hints.c_str());
}

#ifdef __SWITCH__
// PS4NX: a Help item's page over the whole screen: its title, value, the detailed text wrapped in a framed panel, and
// how to turn pages or close it below.
void DrawManualPage(float em) {
    if (manual_open < 0 || manual_open >= int(std::size(kManual))) return;
    const ManualItem& item = kManual[size_t(manual_open)];
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    draw->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize, IM_COL32(0, 0, 0, 225));
    ImFont* font = ImGui::GetFont();
    const float body = ImGui::GetFontSize() * 1.05f, title = ImGui::GetFontSize() * 1.45f;
    const float pw = std::min(io.DisplaySize.x - em * 4.0f, em * 44.0f);
    const float pad = em * 1.4f, wrap = pw - pad * 2.0f;
    const ImVec2 title_size = font->CalcTextSizeA(title, FLT_MAX, wrap, item.label);
    const ImVec2 text_size = font->CalcTextSizeA(body, FLT_MAX, wrap, item.detail);
    const float value_h = item.value[0] ? body * 1.6f : 0.0f;
    // "위치: " + where, in blue under the title
    const std::string where = std::string("\xEC\x9C\x84\xEC\xB9\x98: ") + item.where;
    const ImVec2 where_size = font->CalcTextSizeA(body, FLT_MAX, wrap, where.c_str());
    const float where_h = where_size.y + body * 0.5f;
    const float ph = std::min(io.DisplaySize.y - em * 4.0f,
                              pad * 2.0f + title_size.y + em * 0.6f + where_h + value_h + em * 0.6f + text_size.y + em * 2.2f);
    const ImVec2 p0((io.DisplaySize.x - pw) * 0.5f, (io.DisplaySize.y - ph) * 0.5f);
    const ImVec2 p1(p0.x + pw, p0.y + ph);
    draw->AddRectFilled(p0, p1, IM_COL32(24, 20, 34, 250), em * 0.4f);
    draw->AddRect(p0, p1, IM_COL32(196, 160, 82, 255), em * 0.4f, 0, 2.0f);
    draw->AddRect(ImVec2(p0.x + 4.0f, p0.y + 4.0f), ImVec2(p1.x - 4.0f, p1.y - 4.0f), IM_COL32(196, 160, 82, 90),
                  em * 0.3f, 0, 1.0f);
    draw->PushClipRect(p0, p1, true);
    float y = p0.y + pad;
    draw->AddText(font, title, ImVec2(p0.x + pad, y), IM_COL32(240, 206, 120, 255), item.label, nullptr, wrap);
    y += title_size.y + em * 0.4f;
    draw->AddLine(ImVec2(p0.x + pad, y), ImVec2(p1.x - pad, y), IM_COL32(196, 160, 82, 160), 1.0f);
    y += em * 0.6f;
    draw->AddText(font, body, ImVec2(p0.x + pad, y), IM_COL32(120, 210, 160, 255), where.c_str(), nullptr, wrap);
    y += where_h;
    if (item.value[0]) {
        draw->AddText(font, body, ImVec2(p0.x + pad, y), IM_COL32(150, 200, 255, 255), item.value);
        y += value_h;
    }
    draw->AddText(font, body, ImVec2(p0.x + pad, y), IM_COL32(235, 230, 220, 255), item.detail, nullptr, wrap);
    char page[32];
    std::snprintf(page, sizeof page, "%d / %d", manual_open + 1, int(std::size(kManual)));
    const ImVec2 page_size = font->CalcTextSizeA(body * 0.9f, FLT_MAX, 0.0f, page);
    draw->AddText(font, body * 0.9f, ImVec2(p1.x - pad - page_size.x, p1.y - pad * 0.6f - page_size.y),
                  IM_COL32(170, 160, 150, 255), page);
    draw->PopClipRect();
    // "십자키 위·아래: 이전/다음  ·  A / B: 닫기"
    const char* hint = "\xEC\x8B\xAD\xEC\x9E\x90\xED\x82\xA4\x20\xEC\x9C\x84\xC2\xB7\xEC\x95\x84\xEB\x9E\x98\x3A\x20\xEC\x9D\xB4\xEC\xA0\x84\x2F\xEB\x8B\xA4\xEC\x9D\x8C\x20\x20\xC2\xB7\x20\x20\x41\x20\x2F\x20\x42\x3A\x20\xEB\x8B\xAB\xEA\xB8\xB0";
    const ImVec2 hint_size = ImGui::CalcTextSize(hint);
    draw->AddText(ImVec2((io.DisplaySize.x - hint_size.x) * 0.5f, std::min(p1.y + em * 0.6f, io.DisplaySize.y - em - hint_size.y)),
                  IM_COL32(230, 220, 200, 255), hint);
}

// PS4NX: the rune magic chart over the whole screen, kept to its shape, with how to close it below.
void DrawRuneChart(float em) {
    if (!rune_chart_open) return;
    static ImTextureData* chart = nullptr;
    static bool failed = false;
    if (!chart && !failed) {
        DcpPng::Image image;
        if (DcpPng::DecodeRgba(dcp_rune_chart_png, size_t(dcp_rune_chart_png_end - dcp_rune_chart_png), image)) {
            chart = IM_NEW(ImTextureData)();
            chart->Create(ImTextureFormat_RGBA32, image.width, image.height);
            std::memcpy(chart->GetPixels(), image.rgba.data(), image.rgba.size());
            ImGui::RegisterUserTexture(chart);
        } else {
            failed = true;
        }
    }
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    draw->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize, IM_COL32(0, 0, 0, 235));
    const char* hint = dcp::Tr("A / B: close");
    const float hint_h = ImGui::GetFontSize() * 1.6f;
    if (chart) {
        const float sw = io.DisplaySize.x - em * 2.0f, sh = io.DisplaySize.y - em * 2.0f - hint_h;
        const float iw = float(chart->Width), ih = float(chart->Height);
        const float scale = std::min(sw / iw, sh / ih);
        const ImVec2 size(iw * scale, ih * scale);
        const ImVec2 at((io.DisplaySize.x - size.x) * 0.5f, em + (sh - size.y) * 0.5f);
        draw->AddImage(chart->GetTexRef(), at, ImVec2(at.x + size.x, at.y + size.y));
    }
    const ImVec2 hint_size = ImGui::CalcTextSize(hint);
    draw->AddText(ImVec2((io.DisplaySize.x - hint_size.x) * 0.5f, io.DisplaySize.y - em - hint_size.y),
                  IM_COL32(230, 220, 200, 255), hint);
}

// PS4NX: the credits roll. Gold dust drifts up a deep violet sky while the lines climb from below the screen, fading in at
// the bottom edge and out at the top; titles and headings glow, and the last name stops in the middle and keeps glowing
// until the roll is closed. The text is the makers' own (credits.txt), kept as they wrote it.
enum class CreditStyle { Title, Title2, Subtitle, Heading, Name, Thanks, And, Finale, Dot, Space, Section, Clear };
struct CreditLine {
    CreditStyle style;
    const char* text;
};
constexpr CreditLine kCredits[] = {
    {CreditStyle::Title, "Dragon's Crown Pro"},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Title2, "\xEB\x93\x9C\xEB\x9E\x98\xEA\xB3\xA4\xEC\xA6\x88\x20\xED\x81\xAC\xEB\x9D\xBC\xEC\x9A\xB4\x20\xED\x94\x84\xEB\xA1\x9C"}, // 드래곤즈 크라운 프로
    {CreditStyle::Subtitle, "for Nintendo Switch"},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Heading, "\xEB\x8B\xA4\xED\x9A\x8C\xEC\xB0\xA8\x20\xEA\xB2\x80\xEC\x88\x98"}, // 다회차 검수
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xED\x94\x84\xEC\xA7\x95\xEC\xA7\x95"}, // DC_프징징
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Heading, "\xEC\x98\xA8\xEB\x9D\xBC\xEC\x9D\xB8\x20\xEB\xA9\x80\xED\x8B\xB0\x20\xED\x8C\x8C\xED\x8B\xB0\x20\xEA\xB1\xB0\xEB\x9E\x98\x20\xEC\x8B\x9C\xEC\x8A\xA4\xED\x85\x9C"}, // 온라인 멀티 파티 거래 시스템
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEB\xB2\xBD\xEB\x8F\x8C\xEB\xA9\x94\xEC\x9D\xB4\xEC\xBB\xA4"}, // DC_벽돌메이커
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Heading, "\xEC\xBD\x98\xEC\x86\x94\x20\xEC\xBD\x94\xEC\x98\xB5\x20\xEB\xA9\x80\xED\x8B\xB0"}, // 콘솔 코옵 멀티
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEC\x97\x98\xEB\x8D\x98\xEC\xA3\xBC\xEC\xA3\xBC"}, // DC_엘던주주
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Heading, "\xEC\x8B\xB1\xEA\xB8\x80\x20\xED\x94\x8C\xEB\xA0\x88\xEC\x9D\xB4\x20\xEA\xB2\x80\xEC\x88\x98"}, // 싱글 플레이 검수
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEC\x97\x84\xEA\xB5\xB0\xEC\x95\x84\xEB\xB9\xA0"}, // DC_엄군아빠
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEB\xB2\x8C\xEC\x9D\x98\xEC\xBB\xA4\xEB\xB9\x84"}, // DC_벌의커비
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Heading, "\xEC\xBD\x98\xEC\x86\x94\x20\xEC\xBD\x94\xEC\x98\xB5\x20\xED\x94\x8C\xEB\xA0\x88\xEC\x9D\xB4\x20\xEA\xB2\x80\xEC\x88\x98"}, // 콘솔 코옵 플레이 검수
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\x44\x43\x39\x2F\xEB\xA0\x88\xEA\xB0\xA4"}, // DC_DC9/레갤
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x54\x43\x2D\xEB\xB0\x95\xEB\xB3\xB4\xEC\xB6\x94\xED\x98\x95"}, // TC-박보추형
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Heading, "\xEC\x98\xA8\xEB\x9D\xBC\xEC\x9D\xB8\x20\xEB\xA9\x80\xED\x8B\xB0\x20\xEA\xB2\x80\xEC\x88\x98"}, // 온라인 멀티 검수
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Name, "\x44\x43\x2D\xEB\xA6\xAC\xEB\xB2\x84\xEB\xA6\xAC\xEB\xB2\x84"}, // DC-리버리버
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xED\x95\x98\xEC\x9D\xB4\xEB\xA1\xB1"}, // DC_하이롱
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEB\xB4\x85\xED\x95\x8D\xEB\xB4\x85\xED\x95\x8D\xEC\x9D\x91\xEC\x9D\x91"}, // DC_봅핍봅핍응응
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEB\xB6\x95\xEC\x9D\xB4\xEB\xB6\x95\x28\x44\x43\x5F\x42\x32\x42\x29"}, // DC_붕이붕(DC_B2B)
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEC\x88\x9C\xEC\x82\xB4\xEC\xB9\x98\x6B\x69\x6E\x67"}, // DC_순살치king
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEA\xB0\x80\xEC\x9E\x90"}, // DC_가자
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEC\x95\x84\xEC\x9E\xAC\xEC\x9D\x98\xEA\xBF\x88"}, // DC_아재의꿈
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xED\x9D\xA5\xEC\xB9\xAB\xEB\xBF\xA1\xEB\xBF\x8C\xEB\xA7\x81\x2F\x20\xEB\xA0\x88\xEA\xB2\x94"}, // DC_흥칫뿡뿌링/ 레겔
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEB\xAC\xB4\xEB\xAA\x85"}, // DC_무명
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "DC Yaman"},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Heading, "\xEC\x8B\xB1\xEA\xB8\x80\x20\xED\x94\x8C\xEB\xA0\x88\xEC\x9D\xB4\x20\xEC\x98\xA4\xEB\xA5\x98\x20\xEA\xB2\x80\xEC\x88\x98"}, // 싱글 플레이 오류 검수
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Name, "\x54\x43\x5F\xEB\xAC\xB4\xEA\xB3\xB5\xEC\x9D\xB8"}, // TC_무공인
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x54\x43\x5F\xEC\xBB\xA4\xED\x94\xBC"}, // TC_커피
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "TC_YS"},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x54\x43\x2D\xEC\xB0\xA8\xEC\xB5\x9C\xEC\xB0\xA8\xEC\xB0\xA8"}, // TC-차최차차
    {CreditStyle::Space, nullptr},
    {CreditStyle::Name, "\x54\x43\x2D\xED\x9D\xB0\xED\x98\xB8\xEB\x9E\x91"}, // TC-흰호랑
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Heading, "\xEC\x9C\x88\xEB\x8F\x84\xEC\x9A\xB0\xEC\x9A\xA9\x20\xED\x8F\xAC\xED\x8C\x85\xED\x88\xB4\x20\xEC\xA0\x9C\xEC\x9E\x91"}, // 윈도우용 포팅툴 제작
    {CreditStyle::Space, nullptr},
    {CreditStyle::Section, nullptr},
    {CreditStyle::Name, "\x44\x43\x5F\xEB\xB2\xBD\xEB\x8F\x8C\x20\xEB\xA9\x94\xEC\x9D\xB4\xEC\xBB\xA4"}, // DC_벽돌 메이커
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Dot, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Clear, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Space, nullptr},
    {CreditStyle::Heading, "\xEC\x8A\xA4\xEC\x9C\x84\xEC\xB9\x98\x20\xED\x8F\xAC\xED\x8C\x85\x20\xEC\xA0\x9C\xEC\x9E\x91"}, // 스위치 포팅 제작
    {CreditStyle::Space, nullptr},
    {CreditStyle::Finale, "\xEB\x94\x94\xEC\x8B\x9C\xEC\x9D\xB8\xEC\x82\xAC\xEC\x9D\xB4\xEB\x93\x9C\x20\xEC\x8A\xA4\xEC\x9C\x84\xEC\xB9\x98\x43\x46\x57\x20\xEA\xB0\xA4\xEB\x9F\xAC\xEB\xA6\xAC\x20\x2D\xEB\xA3\xA8\xEC\xB9\xB4\x2D"}, // 디시인사이드 스위치CFW 갤러리 -루카-
};

struct CreditLook {
    float scale; // of the menu font
    float gap;   // after the line, in menu font heights
    ImU32 color;
    ImU32 glow;  // 0: none
};
CreditLook LookOf(CreditStyle style) {
    switch (style) {
    case CreditStyle::Title: return {2.6f, 0.7f, IM_COL32(246, 214, 140, 255), IM_COL32(255, 180, 60, 255)};
    case CreditStyle::Title2: return {1.9f, 0.6f, IM_COL32(250, 244, 230, 255), IM_COL32(200, 150, 255, 255)};
    case CreditStyle::Subtitle: return {1.2f, 0.5f, IM_COL32(190, 178, 160, 255), 0};
    case CreditStyle::Heading: return {1.9f, 1.2f, IM_COL32(206, 168, 255, 255), IM_COL32(150, 90, 255, 255)};
    case CreditStyle::Name: return {1.55f, 1.0f, IM_COL32(244, 240, 232, 255), IM_COL32(150, 120, 255, 255)};
    case CreditStyle::Thanks: return {1.9f, 0.8f, IM_COL32(246, 214, 140, 255), IM_COL32(255, 180, 60, 255)};
    case CreditStyle::And: return {2.4f, 0.8f, IM_COL32(246, 214, 140, 255), IM_COL32(255, 200, 90, 255)};
    case CreditStyle::Finale: return {3.4f, 0.0f, IM_COL32(255, 226, 150, 255), IM_COL32(255, 170, 40, 255)};
    case CreditStyle::Dot: return {0.9f, 0.7f, IM_COL32(246, 214, 140, 255), 0};
    case CreditStyle::Space: return {1.3f, 0.0f, 0, 0};
    case CreditStyle::Section: return {4.0f, 0.0f, 0, 0};
    case CreditStyle::Clear: return {0.0f, 0.0f, 0, 0}; // a whole screen's height, added where it is laid out
    }
    return {1.0f, 0.0f, 0, 0};
}

ImU32 WithAlpha(ImU32 color, float a) {
    const float base = float((color >> 24) & 0xFF) / 255.0f;
    return (color & 0x00FFFFFFu) | (ImU32(std::clamp(base * a, 0.0f, 1.0f) * 255.0f) << 24);
}

// A small diamond (the ornaments at the ends of a heading's rules).
void Diamond(ImDrawList* draw, ImVec2 c, float r, ImU32 color) {
    draw->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), color);
}

// Eases for the credits: out (fast then settling) and back (a little past, then settling).
float EaseOut(float x) {
    const float u = 1.0f - std::clamp(x, 0.0f, 1.0f);
    return 1.0f - u * u * u;
}
float EaseBack(float x) {
    const float u = std::clamp(x, 0.0f, 1.0f) - 1.0f;
    return 1.0f + 2.70158f * u * u * u + 1.70158f * u * u;
}

// A four-pointed twinkle.
void Sparkle(ImDrawList* draw, ImVec2 c, float r, ImU32 color) {
    if (r <= 0.5f || ((color >> 24) & 0xFF) == 0) return;
    const float w = std::max(0.8f, r * 0.18f);
    draw->AddQuadFilled(ImVec2(c.x - r, c.y), ImVec2(c.x, c.y - w), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + w), color);
    draw->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + w, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - w, c.y), color);
    draw->AddCircleFilled(c, w * 1.4f, color);
}

// Bytes in the UTF-8 character that starts with `lead`.
int Utf8Length(unsigned char lead) {
    return lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
}

// A credits line that comes together letter by letter as it climbs (p 0 to 1): each letter rises into place from
// below, swelling a little past its size before it settles, the letters drawing in from wider apart, with a flash of
// glow as it lands. At p 1 the line stands as plain text with its glow.
void DrawRevealText(ImDrawList* draw, ImFont* font, float size, const char* text, ImVec2 at, const CreditLook& look,
                    float a, float p, float glow) {
    const char* const end = text + std::strlen(text);
    int count = 0;
    for (const char* c = text; c < end; c += Utf8Length((unsigned char)*c)) ++count;
    const float full_w = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
    const float centre = at.x + full_w * 0.5f;
    float x = at.x;
    int index = 0;
    for (const char* c = text; c < end; ++index) {
        const char* next = std::min(end, c + Utf8Length((unsigned char)*c));
        const float cw = font->CalcTextSizeA(size, FLT_MAX, 0.0f, c, next).x;
        const float order = count > 1 ? float(index) / float(count - 1) : 0.0f;
        const float cp = std::clamp(p * 1.8f - order * 0.8f, 0.0f, 1.0f);
        if (cp > 0.0f && *c != ' ') {
            const float e = EaseOut(cp), swell = EaseBack(cp);
            const float scale = 0.4f + 0.6f * swell;
            const float cs = size * scale;
            const float cx = x + cw * 0.5f + (x + cw * 0.5f - centre) * (1.0f - e) * 0.6f;
            const float cy = at.y + size * 0.5f + (1.0f - e) * size * 0.9f;
            const ImVec2 pos(cx - cw * scale * 0.5f, cy - cs * 0.5f);
            const float ca = a * std::clamp(cp * 1.6f, 0.0f, 1.0f);
            const float flash = std::sin(3.1416f * cp);
            if (look.glow) {
                const float g = glow + flash * 1.5f;
                const float r = std::max(2.0f, cs * 0.06f) * (1.0f + flash);
                for (int k = 0; k < 8; ++k) {
                    const float ang = float(k) * 0.7854f;
                    draw->AddText(font, cs, ImVec2(pos.x + std::cos(ang) * r, pos.y + std::sin(ang) * r),
                                  WithAlpha(look.glow, ca * 0.09f * g), c, next);
                }
            }
            draw->AddText(font, cs, ImVec2(pos.x + 2.0f, pos.y + 3.0f), IM_COL32(0, 0, 0, ImU32(170 * ca)), c, next);
            draw->AddText(font, cs, pos, WithAlpha(look.color, ca), c, next);
            if (flash > 0.05f) draw->AddText(font, cs, pos, WithAlpha(IM_COL32(255, 255, 255, 255), ca * flash * 0.6f), c, next);
        }
        x += cw;
        c = next;
    }
}

// Three numbers from 0 to 1 for letter or wisp `k` of line `seed`, the same every frame.
void SmokeRandom(uint32_t seed, uint32_t k, float* r) {
    uint32_t h = (seed * 2654435761u) ^ (k * 2246822519u) ^ 0x9E3779B9u;
    for (int n = 0; n < 3; ++n) {
        h ^= h << 13;
        h ^= h >> 17;
        h ^= h << 5;
        r[n] = float(h & 0xFFFF) / 65535.0f;
    }
}

// Soft grey-lilac wisps curling up off a line (or a dot) as it turns to smoke; q runs 0 to 1 over the whole dissolve.
void DrawSmokeWisps(ImDrawList* draw, float left, float width, float mid, float size, float a, float q, uint32_t seed,
                    float t, int count) {
    for (int k = 0; k < count; ++k) {
        float r[3];
        SmokeRandom(seed, uint32_t(k) + 1000u, r);
        const float start = r[0] * 0.6f;
        const float wp = std::clamp((q - start) / 0.4f, 0.0f, 1.0f);
        if (wp <= 0.0f || wp >= 1.0f) continue;
        const float x = left + r[1] * width + std::sin(t * 1.1f + r[2] * 6.2832f + wp * 4.0f) * size * 0.5f * wp;
        const float y = mid - wp * size * (2.2f + r[2] * 1.6f);
        const float rad = size * (0.22f + wp * (0.7f + r[1] * 0.5f));
        const float wa = a * std::sin(3.1416f * wp) * (0.10f + 0.06f * r[2]);
        const ImU32 c = IM_COL32(205, 196, 222, 255);
        draw->AddCircleFilled(ImVec2(x, y), rad * 1.6f, WithAlpha(c, wa * 0.35f), 20);
        draw->AddCircleFilled(ImVec2(x, y), rad, WithAlpha(c, wa * 0.6f), 20);
        draw->AddCircleFilled(ImVec2(x - rad * 0.25f, y - rad * 0.2f), rad * 0.55f, WithAlpha(c, wa * 0.7f), 16);
    }
}

// A credits line dissolving into smoke near the top (q 0 to 1): letter by letter, in a scattered order, each one lifts
// off, swells, sways, blurs into a grey-lilac haze and is gone.
void DrawSmokeText(ImDrawList* draw, ImFont* font, float size, const char* text, ImVec2 at, const CreditLook& look,
                   float a, float q, uint32_t seed, float t) {
    const char* const end = text + std::strlen(text);
    float x = at.x;
    uint32_t index = 0;
    for (const char* c = text; c < end; ++index) {
        const char* next = std::min(end, c + Utf8Length((unsigned char)*c));
        const float cw = font->CalcTextSizeA(size, FLT_MAX, 0.0f, c, next).x;
        float r[3];
        SmokeRandom(seed, index, r);
        const float start = r[0] * 0.5f; // letters leave in a scattered order over the first half
        const float lq = std::clamp((q - start) / 0.5f, 0.0f, 1.0f);
        if (lq < 1.0f && *c != ' ') {
            const float e = lq * lq * (3.0f - 2.0f * lq);
            const float scale = 1.0f + e * (0.5f + r[1] * 0.4f);
            const float cs = size * scale;
            const float rise = e * size * (1.4f + r[1] * 1.4f);
            const float sway = std::sin(t * 1.4f + r[2] * 6.2832f + e * 3.0f) * size * 0.3f * e + (r[2] - 0.5f) * size * 0.9f * e;
            const ImVec2 pos(x + cw * 0.5f - cw * scale * 0.5f + sway, at.y + size * 0.5f - cs * 0.5f - rise);
            const float keep = (1.0f - e) * (1.0f - e);
            // The colour cools from the line's own to smoke.
            const ImU32 smoke = IM_COL32(200, 192, 216, 255);
            const auto mix = [](ImU32 from, ImU32 to, float k) {
                ImU32 out = 0;
                for (int sh = 0; sh < 32; sh += 8) {
                    const float f = float((from >> sh) & 0xFF), g = float((to >> sh) & 0xFF);
                    out |= ImU32(f + (g - f) * k) << sh;
                }
                return out;
            };
            const ImU32 col = mix(look.color, smoke, std::min(1.0f, e * 1.6f));
            if (look.glow && e < 0.6f) {
                const float gr = std::max(2.0f, cs * 0.06f);
                for (int k = 0; k < 8; ++k) {
                    const float ang = float(k) * 0.7854f;
                    draw->AddText(font, cs, ImVec2(pos.x + std::cos(ang) * gr, pos.y + std::sin(ang) * gr),
                                  WithAlpha(look.glow, a * 0.09f * (1.0f - e / 0.6f)), c, next);
                }
            }
            // The blur: copies spread wider as the letter thins, the sharp letter fading under them.
            const float spread = e * cs * 0.16f;
            if (spread > 0.5f) {
                for (int k = 0; k < 6; ++k) {
                    const float ang = float(k) * 1.0472f + e * 2.0f;
                    draw->AddText(font, cs, ImVec2(pos.x + std::cos(ang) * spread, pos.y + std::sin(ang) * spread * 1.4f - spread),
                                  WithAlpha(col, a * 0.22f * std::sqrt(keep) * std::min(1.0f, e * 3.0f)), c, next);
                }
            }
            draw->AddText(font, cs, ImVec2(pos.x + 2.0f, pos.y + 3.0f), IM_COL32(0, 0, 0, ImU32(170 * a * keep)), c, next);
            draw->AddText(font, cs, pos, WithAlpha(col, a * keep), c, next);
        }
        x += cw;
        c = next;
    }
}

#ifdef __SWITCH__
// A feathered, elliptical smoke puff. The transparent outer ring avoids hard disc edges.
// All puffs use the atlas white pixel and one shared draw batch: no textures or GL allocation.
void DrawFinalePuff(ImDrawList* draw, ImVec2 center, float rx, float ry, float angle, ImU32 color, float alpha) {
    if (alpha <= 0.001f || rx <= 0.0f || ry <= 0.0f) return;
    constexpr int N = 12, R = 3;
    constexpr float radii[R] = {0.30f, 0.64f, 1.0f};
    constexpr float opacity[R] = {0.82f, 0.30f, 0.0f};
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    draw->PrimReserve(N * 3 + (R - 1) * N * 6, 1 + R * N);
    const unsigned int first = draw->_VtxCurrentIdx;
    const auto idx = [draw, first](unsigned int i) { draw->PrimWriteIdx(ImDrawIdx(first + i)); };
    for (int j = 0; j < N; ++j) {
        const int next = (j + 1) % N;
        idx(0); idx(1 + j); idx(1 + next);
        for (int ring = 0; ring < R - 1; ++ring) {
            const int a = 1 + ring * N + j, b = 1 + ring * N + next;
            const int c = a + N, d = b + N;
            idx(a); idx(c); idx(d);
            idx(a); idx(d); idx(b);
        }
    }
    draw->PrimWriteVtx(center, uv, WithAlpha(color, alpha));
    const float ca = std::cos(angle), sa = std::sin(angle);
    for (int ring = 0; ring < R; ++ring) {
        const ImU32 col = WithAlpha(color, alpha * opacity[ring]);
        for (int j = 0; j < N; ++j) {
            const float th = float(j) * 6.2831853f / float(N);
            const float x = std::cos(th) * rx * radii[ring], y = std::sin(th) * ry * radii[ring];
            draw->PrimWriteVtx(ImVec2(center.x + x * ca - y * sa, center.y + x * sa + y * ca), uv, col);
        }
    }
}

float FinaleSmooth(float lo, float hi, float x) {
    const float v = std::clamp((x - lo) / (hi - lo), 0.0f, 1.0f);
    return v * v * (3.0f - 2.0f * v);
}

// The final two lines alone erode into slow, curling smoke. No radial flash or shockwave.
// Fixed seeds and elapsed time keep the effect deterministic at any frame rate.
void DrawFinaleSmoke(ImDrawList* draw, ImFont* font, float size, const char* text, ImVec2 at,
                     float width, const CreditLook& look, float a, float q, uint32_t seed, bool main_name) {
    if (q >= 1.0f || a <= 0.0f) return;
    constexpr int bands = 12;
    // Thin irregular strips lose their opacity at different times instead of flying off as intact letters.
    for (int k = 0; k < bands; ++k) {
        float r[3];
        SmokeRandom(seed, uint32_t(k) + 730u, r);
        const float start = 0.035f + 0.15f * (1.0f - float(k) / float(bands - 1)) + r[0] * 0.10f;
        const float e = FinaleSmooth(start, start + 0.32f, q);
        const float keep = (1.0f - e) * (1.0f - e);
        if (keep <= 0.001f) continue;
        const float dx = std::sin(q * 9.0f + r[1] * 6.2831853f) * size * 0.15f * e;
        const float dy = -size * 0.23f * e;
        const float y0 = at.y + size * float(k) / float(bands) + dy;
        const float y1 = at.y + size * float(k + 1) / float(bands) + dy;
        const ImVec2 pos(at.x + dx, at.y + dy);
        draw->PushClipRect(ImVec2(at.x - size, y0), ImVec2(at.x + width + size, y1), true);
        draw->AddText(font, size, pos, WithAlpha(look.color, a * keep), text);
        draw->PopClipRect();
    }
    // Multiple overlapping soft lobes form coherent plumes: the upper smoke curls, widens and thins.
    const int count = main_name ? 48 : 30;
    for (int k = 0; k < count; ++k) {
        float r[3], v[3];
        SmokeRandom(seed, uint32_t(k) + 1800u, r);
        SmokeRandom(seed, uint32_t(k) + 4800u, v);
        const float birth = 0.015f + r[0] * 0.43f;
        const float life = 0.48f + v[0] * 0.20f;
        const float u = (q - birth) / life;
        if (u <= 0.0f || u >= 1.0f) continue;
        const float envelope = FinaleSmooth(0.0f, 0.18f, u) * (1.0f - FinaleSmooth(0.38f, 1.0f, u))
                             * (1.0f - FinaleSmooth(0.82f, 1.0f, q));
        const float plume = r[1] * width;
        const float turn = std::sin(u * 5.3f + r[1] * 7.5f + v[1] * 1.8f);
        const float dx = size * (turn * (0.20f + u * 0.95f) + (v[2] - 0.5f) * u * 2.2f);
        const float dy = size * (0.18f + u * (2.1f + r[2] * 1.55f));
        const ImVec2 center(at.x + plume + dx, at.y + size * (0.55f + 0.30f * v[1]) - dy);
        const float radius = size * (0.13f + 0.55f * u) * (0.75f + v[0] * 0.65f);
        const float angle = turn * 0.8f;
        const float density = a * envelope * (main_name ? 0.32f : 0.25f) * (0.70f + v[2] * 0.30f);
        DrawFinalePuff(draw, center, radius * 1.30f, radius * 1.65f, angle,
                       IM_COL32(91, 85, 108, 255), density * 0.60f);
        DrawFinalePuff(draw, ImVec2(center.x - radius * 0.20f, center.y - radius * 0.18f),
                       radius, radius * 1.35f, angle, IM_COL32(198, 190, 211, 255), density);
    }
}
#endif

// PS4NX: the credits' backdrop, the makers' chosen pictures one after another: each holds for a while with a slow
// zoom and drift, then dissolves into the next, dimmed so the names stay readable. Two 1280x720 textures are reused:
// the one not on screen is filled with the next picture as soon as the dissolve into the current one is over.
constexpr const unsigned char* kCreditJpg[][2] = {
    {dcp_credit_jpg_1, dcp_credit_jpg_1_end}, {dcp_credit_jpg_2, dcp_credit_jpg_2_end},
    {dcp_credit_jpg_3, dcp_credit_jpg_3_end}, {dcp_credit_jpg_4, dcp_credit_jpg_4_end},
    {dcp_credit_jpg_5, dcp_credit_jpg_5_end}, {dcp_credit_jpg_6, dcp_credit_jpg_6_end},
    {dcp_credit_jpg_7, dcp_credit_jpg_7_end},
    {dcp_credit_jpg_8, dcp_credit_jpg_8_end},
    {dcp_credit_jpg_9, dcp_credit_jpg_9_end},
    {dcp_credit_jpg_10, dcp_credit_jpg_10_end},
    {dcp_credit_jpg_11, dcp_credit_jpg_11_end},
    {dcp_credit_jpg_12, dcp_credit_jpg_12_end},
    {dcp_credit_jpg_13, dcp_credit_jpg_13_end},
};
constexpr int kCreditPictureW = 1280, kCreditPictureH = 720;
constexpr float kCreditHold = 7.0f, kCreditDissolve = 1.6f; // seconds per picture, seconds of dissolve at its end

// Decodes picture `index` straight into `tex` and queues it for the GPU; false when the JPEG is bad.
bool LoadCreditPicture(ImTextureData* tex, int index) {
    const unsigned char* begin = kCreditJpg[index][0];
    const unsigned char* end = kCreditJpg[index][1];
    int w = 0, h = 0, c = 0;
    stbi_uc* rgba = stbi_load_from_memory(begin, int(end - begin), &w, &h, &c, 4);
    if (!rgba) return false;
    const bool fits = w == kCreditPictureW && h == kCreditPictureH;
    if (fits) {
        std::memcpy(tex->GetPixels(), rgba, size_t(w) * size_t(h) * 4);
        if (tex->Status == ImTextureStatus_OK || tex->Status == ImTextureStatus_WantUpdates) {
            ImTextureRect all;
            all.x = 0;
            all.y = 0;
            all.w = (unsigned short)w;
            all.h = (unsigned short)h;
            tex->UpdateRect = all;
            tex->Updates.resize(0);
            tex->Updates.push_back(all);
            tex->SetStatus(ImTextureStatus_WantUpdates);
        } // still WantCreate: the first upload takes the new pixels
    }
    stbi_image_free(rgba);
    return fits;
}

bool DrawCreditPictures(ImDrawList* draw, float W, float H, float t, float intro) {
    constexpr int kCount = int(std::size(kCreditJpg));
    static ImTextureData* slots[2] = {nullptr, nullptr};
    static long loaded[2] = {-1, -1}; // which step of the show each slot holds
    static bool failed = false;
    if (failed) return false;
    if (!slots[0]) {
        for (auto& slot : slots) {
            slot = IM_NEW(ImTextureData)();
            slot->Create(ImTextureFormat_RGBA32, kCreditPictureW, kCreditPictureH);
            ImGui::RegisterUserTexture(slot);
        }
    }
    const long step = long(t / kCreditHold);
    // The picture on screen and the one dissolving in next (after the first frame only the next one is ever decoded).
    for (long want : {step, step + 1}) {
        const int s = int(want & 1);
        if (loaded[s] == want) continue;
        if (!LoadCreditPicture(slots[s], int(want % kCount))) {
            failed = true;
            return false;
        }
        loaded[s] = want;
    }
    if (loaded[step & 1] != step) return false;
    const auto show = [&](long which, float alpha) {
        if (alpha <= 0.0f || loaded[which & 1] != which) return;
        // Ken Burns: zoom in from 100% to 110% over the picture's time on screen, drifting one way or the other.
        const float life = std::clamp((t - float(which) * kCreditHold) / (kCreditHold + kCreditDissolve), 0.0f, 1.0f);
        const float zoom = 1.0f + 0.10f * life;
        const float span = 1.0f / zoom, room = 1.0f - span;
        const float dir = (which & 1) ? 1.0f : -1.0f;
        const float ux = room * (0.5f + 0.5f * dir * (life - 0.5f)), uy = room * (0.5f - 0.3f * (life - 0.5f));
        // Cover the screen, keeping 16:9.
        const float pic = float(kCreditPictureW) / float(kCreditPictureH), scr = W / H;
        float cw = 1.0f, ch = 1.0f;
        if (scr > pic) ch = pic / scr; else cw = scr / pic;
        const ImVec2 uv0((1.0f - cw) * 0.5f + ux * cw, (1.0f - ch) * 0.5f + uy * ch);
        const ImVec2 uv1(uv0.x + span * cw, uv0.y + span * ch);
        draw->AddImage(slots[which & 1]->GetTexRef(), ImVec2(0.0f, 0.0f), ImVec2(W, H), uv0, uv1,
                       #ifdef __SWITCH__
                       IM_COL32(255, 239, 212, ImU32(255.0f * std::clamp(alpha * intro, 0.0f, 1.0f))));
#else
                       IM_COL32(255, 255, 255, ImU32(255.0f * std::clamp(alpha * intro, 0.0f, 1.0f))));
#endif
    };
    show(step, 1.0f);
    const float into_next = (t - (float(step + 1) * kCreditHold - kCreditDissolve)) / kCreditDissolve;
    show(step + 1, EaseOut(into_next));
    // Dim it so the names read: an even veil, darker down the middle where the lines climb, and a warm floor.
    draw->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(W, H), IM_COL32(6, 2, 12, ImU32(120 * intro)));
    const ImU32 edge = IM_COL32(6, 2, 12, 0), middle = IM_COL32(6, 2, 12, ImU32(110 * intro));
    draw->AddRectFilledMultiColor(ImVec2(W * 0.2f, 0.0f), ImVec2(W * 0.5f, H), edge, middle, middle, edge);
    draw->AddRectFilledMultiColor(ImVec2(W * 0.5f, 0.0f), ImVec2(W * 0.8f, H), middle, edge, edge, middle);
    draw->AddRectFilledMultiColor(ImVec2(0.0f, H * 0.7f), ImVec2(W, H), IM_COL32(48, 22, 10, 0), IM_COL32(48, 22, 10, 0),
                                  IM_COL32(48, 22, 10, ImU32(150 * intro)), IM_COL32(48, 22, 10, ImU32(150 * intro)));
    return true;
}

#ifdef __SWITCH__
// 1970s theatrical print treatment, exclusive to the credits. No post-process target,
// texture allocation, readback or per-frame heap allocation beyond the existing draw list.
ImU32 CreditFilmTone(ImU32 c) {
    const float r = float(c & 255u), g = float((c >> 8) & 255u), b = float((c >> 16) & 255u);
    const float l = r * 0.299f + g * 0.587f + b * 0.114f;
    const auto byte = [](float x) { return ImU32(std::clamp(x, 0.0f, 255.0f)); };
    return (c & 0xFF000000u) | byte(0.84f * r + 0.16f * l + 0.035f * l) |
           (byte(0.84f * g + 0.16f * l) << 8) | (byte((0.84f * b + 0.16f * l) * 0.91f) << 16);
}

void DrawCreditFilm(ImDrawList* draw, float W, float H, float t, float intro, int first_vertex) {
    if (intro <= 0.0f || W <= 0.0f || H <= 0.0f) return;
    const float px = H / 720.0f;
    // Very small gate weave and overscan. Do not disturb the scroll clock or its clipping.
    const float dx = (0.65f * std::sin(t * 4.1f) + 0.22f * std::sin(t * 9.3f)) * px * intro;
    const float dy = (0.50f * std::sin(t * 3.2f + 0.8f) + 0.16f * std::sin(t * 7.6f)) * px * intro;
    const float zoom = 1.0f + 0.004f * intro;
    for (int i = first_vertex; i < draw->VtxBuffer.Size; ++i) {
        ImDrawVert& vert = draw->VtxBuffer[i];
        vert.pos.x = W * 0.5f + (vert.pos.x - W * 0.5f) * zoom + dx;
        vert.pos.y = H * 0.5f + (vert.pos.y - H * 0.5f) * zoom + dy;
    }

    // Restrained exposure drift: continuous and low contrast, not a strobe.
    const float drift = 0.5f + 0.5f * std::sin(t * 2.7f + 0.32f * std::sin(t * 4.9f));
    draw->AddRectFilled(ImVec2(0, 0), ImVec2(W, H),
                        WithAlpha(IM_COL32(34, 20, 9, 255), intro * (0.018f + 0.021f * drift)));

    // Soft optical falloff at the edges, with a clear central reading area.
    const ImU32 clear = IM_COL32(18, 9, 3, 0);
    const ImU32 edge = WithAlpha(IM_COL32(18, 9, 3, 255), intro * 0.30f);
    const ImU32 corner = WithAlpha(IM_COL32(18, 9, 3, 255), intro * 0.44f);
    const float vx = W * 0.19f, vy = H * 0.20f;
    draw->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W, vy), edge, edge, clear, clear);
    draw->AddRectFilledMultiColor(ImVec2(0, H - vy), ImVec2(W, H), clear, clear, edge, edge);
    draw->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(vx, H), corner, clear, clear, corner);
    draw->AddRectFilledMultiColor(ImVec2(W - vx, 0), ImVec2(W, H), clear, corner, corner, clear);

    // Sparse fine-grain specks on a fixed 24 fps film clock, independent of runtime FPS.
    // Use small unrounded quads so the additional geometry stays bounded.
    const uint32_t frame = uint32_t(t * 24.0f);
    constexpr int kGrains = 1200;
    for (int k = 0; k < kGrains; ++k) {
        float r[3];
        SmokeRandom(frame + 19070u, uint32_t(k) + 1u, r);
        const float x = r[0] * W, y = r[1] * H;
        const float sz = px * (0.65f + 1.45f * r[2]);
        const bool light = (k & 1) != 0;
        const float a = intro * (0.045f + 0.08f * r[2]);
        const ImU32 col = light ? IM_COL32(255, 237, 196, 255) : IM_COL32(24, 14, 8, 255);
        draw->AddRectFilled(ImVec2(x, y), ImVec2(x + sz, y + sz), WithAlpha(col, a));
    }

    // Dust and hair are intermittent defects, not scrolling scanlines.
    const uint32_t dust_frame = uint32_t(t * 12.0f);
    for (int k = 0; k < 9; ++k) {
        float r[3], v[3];
        SmokeRandom(dust_frame + 301u, uint32_t(k) + 1u, r);
        SmokeRandom(dust_frame + 1301u, uint32_t(k) + 1u, v);
        const ImVec2 p(r[0] * W, r[1] * H);
        const float rad = px * (0.75f + 2.0f * r[2]);
        const float a = intro * (0.07f + 0.15f * v[0]);
        const ImU32 col = (k & 1) ? IM_COL32(238, 216, 175, 255) : IM_COL32(29, 19, 12, 255);
        draw->AddCircleFilled(p, rad, WithAlpha(col, a), 7);
        if (k == 0 && v[1] > 0.72f)
            draw->AddBezierCubic(p, ImVec2(p.x + px * 4, p.y + px * 6),
                                 ImVec2(p.x - px * 6, p.y + px * 11),
                                 ImVec2(p.x + px * 2, p.y + px * 15),
                                 WithAlpha(col, a * 0.65f), std::max(0.6f, px * 0.8f), 8);
    }
    // One short-lived reel scratch at the edge, never over the central names.
    const uint32_t reel = uint32_t(t / 2.8f);
    const float phase = std::fmod(t, 2.8f);
    float r[3];
    SmokeRandom(reel + 1970u, 73u, r);
    if (r[0] > 0.28f && phase < 0.36f) {
        const float a = intro * std::sin(phase / 0.36f * 3.14159265f) * 0.16f;
        const float x = W * (r[1] < 0.5f ? 0.06f + r[2] * 0.15f : 0.79f + r[2] * 0.15f);
        const float y = H * (0.02f + r[1] * 0.3f);
        draw->AddLine(ImVec2(x, y), ImVec2(x + px * 0.8f, std::min(H, y + H * 0.55f)),
                      WithAlpha(IM_COL32(233, 209, 165, 255), a), std::max(0.6f, px * 0.8f));
    }
}
#endif

void DrawCredits(float em) {
    if (!credits_open) return;
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    const float t = std::chrono::duration<float>(std::chrono::steady_clock::now() - credits_started).count();
    ImFont* font = ImGui::GetFont();
    const float base = ImGui::GetFontSize();
    // Where each line sits in the roll, and where the roll stops: after the screen has emptied (Clear), the lines from
    // there to the end climb on their own and stop with their block in the middle of the screen.
    float offsets[std::size(kCredits)];
    float total = 0.0f, finale_top = -1.0f, finale_bottom = 0.0f;
    for (size_t i = 0; i < std::size(kCredits); ++i) {
        const CreditLook look = LookOf(kCredits[i].style);
        offsets[i] = total;
        if (kCredits[i].style == CreditStyle::Clear) {
            total += H;
            finale_top = -1.0f;
            continue;
        }
        if (finale_top < 0.0f && kCredits[i].text) finale_top = total;
        finale_bottom = total + base * look.scale;
        total += base * look.scale + base * look.gap;
    }
    if (finale_top < 0.0f) finale_top = finale_bottom;
    const float speed = H / 13.0f; // a screen's height every 13 seconds
    const float stop = H * 0.5f + (finale_top + finale_bottom) * 0.5f;
    const float scroll = std::min(t * speed, stop);
    const bool held = t * speed >= stop;
    // The finale stays a while, dissolves into curling smoke on Switch, and closes after the platform-specific delay
    // (the last of those seconds fading everything out).
#ifdef __SWITCH__
    constexpr float kFinaleStay = 3.0f, kFinaleBurst = 5.4f, kAfterFinale = 5.0f;
#else
    constexpr float kFinaleStay = 4.0f, kFinaleBurst = 2.6f, kAfterFinale = 2.0f;
#endif
    const float burst_at = stop / speed + kFinaleStay;
    const float finale_out = std::clamp((t - burst_at) / kFinaleBurst, 0.0f, 1.0f);
    const float close_at = burst_at + kFinaleBurst + kAfterFinale;
    if (t >= close_at) {
        credits_open = false;
        return;
    }
    const float outro = std::clamp((t - (close_at - 1.0f)) / 1.0f, 0.0f, 1.0f);
    const float intro = std::min(std::clamp(t / 1.2f, 0.0f, 1.0f), 1.0f - outro); // the whole roll fades in, and out
    draw->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize, IM_COL32(0, 0, 0, ImU32(250 * std::clamp(t / 1.2f, 0.0f, 1.0f))));
#ifdef __SWITCH__
    const int film_first_vertex = draw->VtxBuffer.Size;
#endif
    if (DrawCreditPictures(draw, W, H, t, intro)) {
        // The pictures are the backdrop; the old violet sky is only the fallback.
    } else {
    // The sky: deep violet at the top to black, a warm glow rising from the bottom.
    draw->AddRectFilledMultiColor(ImVec2(0.0f, 0.0f), ImVec2(W, H * 0.6f), IM_COL32(34, 14, 58, ImU32(255 * intro)),
                                  IM_COL32(34, 14, 58, ImU32(255 * intro)), IM_COL32(8, 4, 14, ImU32(255 * intro)),
                                  IM_COL32(8, 4, 14, ImU32(255 * intro)));
    draw->AddRectFilledMultiColor(ImVec2(0.0f, H * 0.6f), ImVec2(W, H), IM_COL32(8, 4, 14, ImU32(255 * intro)),
                                  IM_COL32(8, 4, 14, ImU32(255 * intro)), IM_COL32(48, 22, 10, ImU32(255 * intro)),
                                  IM_COL32(48, 22, 10, ImU32(255 * intro)));
    }
#ifdef __SWITCH__
    // Warm print base and subtle amber light leakage, behind the names.
    draw->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), WithAlpha(IM_COL32(117, 70, 31, 255), intro * 0.085f));
    const ImU32 warm_edge = WithAlpha(IM_COL32(190, 94, 28, 255), intro * 0.085f);
    const ImU32 warm_clear = IM_COL32(190, 94, 28, 0);
    draw->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W * 0.28f, H),
                                  warm_edge, warm_clear, warm_clear, warm_edge);
#endif
    // Gold and violet dust: each mote has its own column, pace, size and twinkle.
    constexpr int kMotes = 110;
    for (int i = 0; i < kMotes; ++i) {
        uint32_t h = uint32_t(i) * 2654435761u;
        const auto next = [&h] {
            h ^= h << 13;
            h ^= h >> 17;
            h ^= h << 5;
            return float(h & 0xFFFF) / 65535.0f;
        };
        const float x = next() * W, pace = 18.0f + next() * 46.0f, phase = next() * 6.2832f, size = 0.8f + next() * 2.2f;
        const bool violet = next() < 0.3f;
        const float sway = std::sin(t * (0.4f + next() * 0.6f) + phase) * em * 0.6f;
        const float y = H + 10.0f - std::fmod(t * pace * (H / 720.0f) + next() * (H + 20.0f), H + 20.0f);
        const float twinkle = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(t * (1.5f + next() * 2.5f) + phase));
        const float a = twinkle * intro * std::clamp(y / (H * 0.25f), 0.0f, 1.0f);
        const ImU32 c = violet ? IM_COL32(190, 150, 255, 255) : IM_COL32(255, 214, 130, 255);
        draw->AddCircleFilled(ImVec2(x + sway, y), size * 2.6f, WithAlpha(c, a * 0.12f));
        draw->AddCircleFilled(ImVec2(x + sway, y), size, WithAlpha(c, a));
    }

    const float fade = H * 0.04f; // only a guard at the very edge; lines leave as smoke
    size_t finale_from = 0; // the lines after the last Clear stay together in the middle until the finale bursts
    for (size_t i = 0; i < std::size(kCredits); ++i)
        if (kCredits[i].style == CreditStyle::Clear) finale_from = i + 1;
    for (size_t i = 0; i < std::size(kCredits); ++i) {
        const CreditLine& line = kCredits[i];
        CreditLook look = LookOf(line.style);
#ifdef __SWITCH__
        look.color = CreditFilmTone(look.color);
        if (look.glow) look.glow = CreditFilmTone(look.glow);
#endif
        float size = base * look.scale;
        // PS4NX: a line too wide for the screen (the maker's full credit) is set smaller so none of it is cut.
        if (line.text) {
            const float room = W * 0.92f;
            const float wide = font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.text).x;
            if (wide > room) size *= room / wide;
        }
        const float y = H + offsets[i] - scroll;
        if (y + size < 0.0f || y > H) continue;
        const float mid = y + size * 0.5f;
        // Arriving: the line is built while it climbs the bottom third of the screen. Leaving: from a little above the
        // middle it turns to smoke letter by letter and is gone before the top edge.
        const float a = intro * std::clamp(mid / fade, 0.0f, 1.0f);
        const float p = std::clamp((H * 0.97f - mid) / (H * 0.32f), 0.0f, 1.0f);
        const float smoke = i >= finale_from ? finale_out : std::clamp((H * 0.42f - mid) / (H * 0.30f), 0.0f, 1.0f);
#ifdef __SWITCH__
        if (i >= finale_from && finale_out > 0.0f && line.text) {
            const float width = font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.text).x;
            DrawFinaleSmoke(draw, font, size, line.text, ImVec2((W - width) * 0.5f, y),
                            width, look, a, finale_out, uint32_t(i + 1), line.style == CreditStyle::Finale);
            continue; // do not draw the old flash, rings, sparks or ornaments during the dissolve
        }
#endif
        if (i >= finale_from && line.style == CreditStyle::Finale && finale_out > 0.0f && line.text) {
            // The burst: a flash at the name, a ring of light running out, gold and violet sparks flung outwards.
            const float q = finale_out, ts_w = font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.text).x;
            const ImVec2 c(W * 0.5f, mid);
            const float flash = (1.0f - q) * (1.0f - q);
            draw->AddCircleFilled(c, ts_w * (0.6f + 0.8f * EaseOut(q)), WithAlpha(IM_COL32(255, 230, 170, 255), a * 0.18f * flash));
            draw->AddCircleFilled(c, ts_w * (0.3f + 0.4f * EaseOut(q)), WithAlpha(IM_COL32(255, 250, 230, 255), a * 0.30f * flash));
            for (int ring = 0; ring < 2; ++ring) {
                const float rq = std::clamp(q * 1.4f - float(ring) * 0.25f, 0.0f, 1.0f);
                if (rq <= 0.0f || rq >= 1.0f) continue;
                draw->AddCircle(c, ts_w * 0.4f + EaseOut(rq) * H * 0.55f, WithAlpha(IM_COL32(255, 214, 140, 255), a * (1.0f - rq) * 0.8f),
                                96, (1.0f - rq) * base * 0.35f + 1.0f);
            }
            uint32_t h = 0x9E3779B9u;
            for (int k = 0; k < 36; ++k) {
                h ^= h << 13;
                h ^= h >> 17;
                h ^= h << 5;
                const float ang = float(h & 0xFFFF) / 65535.0f * 6.2832f;
                const float reach = 0.35f + float((h >> 16) & 0xFF) / 255.0f * 0.65f;
                const float r = ts_w * 0.2f + EaseOut(q) * H * 0.6f * reach;
                const ImVec2 sp(c.x + std::cos(ang) * r, c.y + std::sin(ang) * r * 0.7f + q * q * base * 2.0f);
                Sparkle(draw, sp, base * (0.3f + 0.5f * reach) * (1.0f - q * 0.6f),
                        WithAlpha(k % 3 ? IM_COL32(255, 220, 140, 255) : IM_COL32(210, 180, 255, 255), a * (1.0f - q)));
            }
        }
        if (a <= 0.0f || p <= 0.0f || smoke >= 1.0f) continue;
        const float ep = EaseOut(p);
        const float stay = 1.0f - std::min(1.0f, smoke * 1.6f); // the line's ornaments go first
        if (line.style == CreditStyle::Dot) {
            const ImVec2 c(W * 0.5f, mid);
            const float pop = EaseBack(p);
            const float lift = smoke * smoke * base * 1.5f;
            draw->AddCircleFilled(ImVec2(c.x, c.y - lift), base * 0.45f * pop * (1.0f + smoke), WithAlpha(look.color, a * 0.15f * ep * (1.0f - smoke)));
            draw->AddCircleFilled(ImVec2(c.x, c.y - lift), base * 0.14f * pop, WithAlpha(look.color, a * ep * (1.0f - smoke) * (1.0f - smoke)));
            Sparkle(draw, c, base * 0.7f * pop, WithAlpha(IM_COL32(255, 240, 200, 255), a * std::sin(3.1416f * p) * 0.8f));
            if (smoke > 0.0f) DrawSmokeWisps(draw, c.x - base * 0.3f, base * 0.6f, mid, base, a, smoke, uint32_t(i + 1), t, 3);
            continue;
        }
        if (!line.text) continue;
        const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.text);
        const ImVec2 at((W - ts.x) * 0.5f, y);
        float glow = 1.0f;
        if (line.style == CreditStyle::Finale) glow = held ? 1.0f + 0.6f * std::sin(t * 2.2f) : 1.0f;
        if (smoke > 0.0f) {
            DrawSmokeText(draw, font, size, line.text, at, look, a, smoke, uint32_t(i + 1), t);
            int letters = 0;
            for (const char* c = line.text; *c; c += Utf8Length((unsigned char)*c)) ++letters;
            DrawSmokeWisps(draw, at.x, ts.x, mid, size, a, smoke, uint32_t(i + 1), t, std::clamp(letters + 4, 6, 22));
        } else {
#ifdef __SWITCH__
            // Faint amber halation under settled lettering; keep the crisp foreground glyphs.
            if (p >= 1.0f && look.glow) {
                const float radius = std::max(0.8f, size * 0.045f);
                for (int k = 0; k < 4; ++k) {
                    const float ang = float(k) * 1.5707963f;
                    draw->AddText(font, size, ImVec2(at.x + std::cos(ang) * radius, at.y + std::sin(ang) * radius),
                                  WithAlpha(IM_COL32(255, 165, 74, 255), a * 0.055f), line.text);
                }
            }
#endif
            DrawRevealText(draw, font, size, line.text, at, look, a, p, glow);
        }
        // A burst of gold sparks as the line comes together.
        if (p > 0.25f && p < 1.0f) {
            const float q = (p - 0.25f) / 0.75f;
            uint32_t h = uint32_t(i + 1) * 2246822519u;
            for (int k = 0; k < 14; ++k) {
                h ^= h << 13;
                h ^= h >> 17;
                h ^= h << 5;
                const float ang = float(h & 0xFFFF) / 65535.0f * 6.2832f;
                const float reach = 0.6f + float((h >> 16) & 0xFF) / 255.0f * 0.8f;
                const float r = ts.x * 0.25f + EaseOut(q) * size * 2.2f * reach;
                const ImVec2 c(W * 0.5f + std::cos(ang) * (ts.x * 0.3f + r), mid + std::sin(ang) * r * 0.45f);
                Sparkle(draw, c, base * (0.25f + 0.35f * reach) * (1.0f - q * 0.5f),
                        WithAlpha(k & 1 ? IM_COL32(255, 220, 140, 255) : IM_COL32(210, 180, 255, 255), a * (1.0f - q)));
            }
        }
        // A streak of light drawn out under the line as it arrives.
        if (line.style == CreditStyle::Name || line.style == CreditStyle::Thanks || line.style == CreditStyle::And) {
            const float sw = ts.x * 1.1f * ep, sy = y + size * 1.08f;
            const float sa = a * std::sin(3.1416f * std::min(p * 1.15f, 1.0f));
            draw->AddRectFilledMultiColor(ImVec2(W * 0.5f - sw * 0.5f, sy - 1.0f), ImVec2(W * 0.5f, sy + 1.0f),
                                          WithAlpha(IM_COL32(255, 210, 130, 255), 0.0f), WithAlpha(IM_COL32(255, 230, 170, 255), sa),
                                          WithAlpha(IM_COL32(255, 230, 170, 255), sa), WithAlpha(IM_COL32(255, 210, 130, 255), 0.0f));
            draw->AddRectFilledMultiColor(ImVec2(W * 0.5f, sy - 1.0f), ImVec2(W * 0.5f + sw * 0.5f, sy + 1.0f),
                                          WithAlpha(IM_COL32(255, 230, 170, 255), sa), WithAlpha(IM_COL32(255, 210, 130, 255), 0.0f),
                                          WithAlpha(IM_COL32(255, 210, 130, 255), 0.0f), WithAlpha(IM_COL32(255, 230, 170, 255), sa));
        }
        if (line.style == CreditStyle::Heading) {
            // Gold rules drawn out to both sides, a diamond at each end.
            const float cy = mid, inset = em * 0.8f, len = std::max(em * 4.0f, ts.x * 0.45f) * ep;
            const ImU32 rc = WithAlpha(IM_COL32(232, 196, 120, 255), a * 0.9f * ep * stay);
            draw->AddLine(ImVec2(at.x - inset - len, cy), ImVec2(at.x - inset, cy), rc, 1.6f);
            draw->AddLine(ImVec2(at.x + ts.x + inset, cy), ImVec2(at.x + ts.x + inset + len, cy), rc, 1.6f);
            Diamond(draw, ImVec2(at.x - inset - len, cy), base * 0.22f * EaseBack(p), rc);
            Diamond(draw, ImVec2(at.x + ts.x + inset + len, cy), base * 0.22f * EaseBack(p), rc);
            Diamond(draw, ImVec2(at.x - inset, cy), base * 0.12f, rc);
            Diamond(draw, ImVec2(at.x + ts.x + inset, cy), base * 0.12f, rc);
        } else if (line.style == CreditStyle::Title && p >= 1.0f) {
            // A light sweeping across the title.
            const float sweep = std::fmod(t * 0.45f, 1.6f) - 0.3f;
            const float sx = at.x + ts.x * sweep, band = ts.x * 0.12f;
            draw->PushClipRect(ImVec2(std::max(at.x, sx - band), at.y), ImVec2(std::min(at.x + ts.x, sx + band), at.y + size), true);
            draw->AddText(font, size, at, WithAlpha(IM_COL32(255, 255, 240, 255), a * 0.55f * stay), line.text);
            draw->PopClipRect();
        } else if (line.style == CreditStyle::Finale && held && finale_out < 0.34f) {
            // Rays behind the last name once it has stopped.
            const ImVec2 c(W * 0.5f, mid);
            for (int k = 0; k < 16; ++k) {
                const float ang = float(k) * 0.3927f + t * 0.15f;
                const float r0 = ts.x * 0.7f, r1 = ts.x * (1.1f + 0.15f * std::sin(t * 1.7f + float(k)));
                draw->AddLine(ImVec2(c.x + std::cos(ang) * r0, c.y + std::sin(ang) * r0 * 0.6f),
                              ImVec2(c.x + std::cos(ang) * r1, c.y + std::sin(ang) * r1 * 0.6f),
                              WithAlpha(IM_COL32(255, 200, 100, 255), a * 0.25f * (1.0f - std::min(1.0f, finale_out * 3.0f))), 2.0f);
            }
        }
    }
#ifdef __SWITCH__
    DrawCreditFilm(draw, W, H, t, intro, film_first_vertex);
#endif
    const char* hint = dcp::Tr("A / B: close");
    const ImVec2 hint_size = ImGui::CalcTextSize(hint);
    draw->AddText(ImVec2(W - em - hint_size.x, H - em - hint_size.y), IM_COL32(170, 160, 140, ImU32(200 * intro)), hint);
}

#ifdef DCP_SWITCH_OPENGL_ONLY
void DrawTransferWarning() {
    const auto screen = ImGui::GetIO().DisplaySize;
    const float k = std::min(screen.x/1280.f, screen.y/720.f);
    if (k <= 0) return;
    auto* dl = ImGui::GetForegroundDrawList();
    auto* font = ImGui::GetFont();
    const auto pt = [&](float x, float y) {
        return ImVec2(std::round(screen.x*.5f+x*k),std::round(screen.y*.5f+y*k));
    };
    const auto label = [&](float x, float y, float px, ImU32 color, const char* str) {
        const auto dim = font->CalcTextSizeA(px*k,FLT_MAX,0.f,str);
        const auto pos = pt(x,y);
        dl->AddText(font,px*k,{pos.x-dim.x*.5f,pos.y-dim.y*.5f},color,str);
    };
    const bool ko = std::string_view(dcp::Tr("Change")) == "변경";
    const bool ja = !ko && std::string_view(dcp::Tr("Change")) != "Change";
    dl->AddRectFilled({0,0},screen,IM_COL32(5,3,10,185));
    dl->AddRectFilled(pt(-354,-157),pt(354,157),IM_COL32(24,17,22,255),14*k);
    dl->AddRect(pt(-354,-157),pt(354,157),kMenuGold,14*k,0,2*k);
    dl->AddRect(pt(-346,-149),pt(346,149),kMenuRule,10*k);
    label(0,-105,31,kMenuGold,ko ? "기능 사용 제한" : ja ? "機能の制限" : "Feature unavailable");
    dl->AddLine(pt(-304,-65),pt(-12,-65),kMenuRule,2*k);
    dl->AddLine(pt(12,-65),pt(304,-65),kMenuRule,2*k);
    MenuDiamond(dl,pt(0,-65),7*k);
    label(0,-17,24,kMenuIvory,ko ? "멀티플레이 중에는 사용할 수 없습니다." :
          ja ? "マルチプレイ中は使用できません。" : "This feature is unavailable in multiplayer.");
    label(0,23,23,kMenuIvory,ko ? "멀티플레이를 종료한 후 다시 시도해 주세요." :
          ja ? "マルチプレイを終了してからお試しください。" : "Leave multiplayer and try again.");
    dl->AddLine(pt(-304,65),pt(304,65),kMenuRule,k);
    DrawAButton(dl,pt(-104,105),14*k,kMenuGold);
    label(-55,105,21,kMenuIvory,ko ? "확인" : ja ? "確認" : "OK");
    dl->AddLine(pt(0,94),pt(0,116),kMenuRule,k);
    dl->AddCircleFilled(pt(40,105),14*k,kMenuGold,24);
    label(40,105,20,IM_COL32(35,24,19,255),"B");
    label(96,105,21,kMenuIvory,ko ? "닫기" : ja ? "閉じる" : "Close");
}
#endif

// PS4NX: while the log files are being sent, the QR code and the address beside the menu (and the server kept alive).
void DrawLogShare(float panel_width, float em) {
    LogShareStatus st;
    log_share_status(&st);
#ifdef DCP_SWITCH_OPENGL_ONLY
    // A room may become active after the QR panel was opened.
    if (st.running && BlockRoomTransfer(st.mode)) {
        log_share_stop();
        st.running = 0;
    }
    if (transfer_warning_open) {
        DrawTransferWarning();
        return;
    }
#endif
    if (!st.running) return;
    log_share_keepalive();
    static std::string qr_url;
    static uint8_t modules[41 * 41];
    static int qr_n = 0;
    if (qr_url != st.url) {
        qr_url = st.url;
        if (!qr_encode(st.url, modules, int(sizeof(modules)), &qr_n)) qr_n = 0;
    }
    static unsigned seen_generation = st.generation;
    if (st.generation != seen_generation) {
        seen_generation = st.generation;
        nx_restart_pending = true; // new mods apply after a restart
    }
#ifdef DCP_SWITCH_OPENGL_ONLY
    DrawQrPanel(&st, modules, qr_n);
    return;
#endif
    const ImGuiIO& io = ImGui::GetIO();
    const float gap = std::max((io.DisplaySize.x - panel_width) * 0.5f, em * 8.0f);
    const float win_w = std::min(em * 17.0f, gap - em);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - gap * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(win_w, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.96f);
    ImGui::Begin("##log_share", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoInputs);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.35f, 1.0f), "%s", dcp::Tr("Scan with the phone's camera"));
    if (qr_n > 0) {
        const float avail = ImGui::GetContentRegionAvail().x;
        const float cell = std::floor(avail / float(qr_n + 8));
        const float total = cell * float(qr_n + 8);
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const ImVec2 at(cursor.x + std::floor((avail - total) * 0.5f), cursor.y);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(at, ImVec2(at.x + total, at.y + total), IM_COL32(255, 255, 255, 255));
        for (int y = 0; y < qr_n; ++y)
            for (int x = 0; x < qr_n; ++x)
                if (modules[y * qr_n + x]) {
                    const ImVec2 a(at.x + float(x + 4) * cell, at.y + float(y + 4) * cell);
                    draw->AddRectFilled(a, ImVec2(a.x + cell, a.y + cell), IM_COL32(0, 0, 0, 255));
                }
        ImGui::Dummy(ImVec2(avail, total));
    }
    ImGui::SetWindowFontScale(0.85f);
    ImGui::TextUnformatted(st.url);
    ImGui::SetWindowFontScale(1.0f);
    if (st.mode == LOG_SHARE_MODS || st.mode == LOG_SHARE_SAVES) {
        if (st.receive_total > 0)
            ImGui::Text("%s %lld%%", dcp::Tr("Receiving"), st.receiving * 100 / st.receive_total);
        ImGui::Text("%s %d   %s %d:%02d",
                    dcp::Tr(st.mode == LOG_SHARE_SAVES ? "Save files installed:" : "Mod files installed:"), st.installed,
                    dcp::Tr("Stops in"),
                    st.seconds_left / 60, st.seconds_left % 60);
        if (st.mode == LOG_SHARE_SAVES && st.downloads > 0) ImGui::Text("%s %d", dcp::Tr("Saves taken out:"), st.downloads);
        if (st.last[0]) ImGui::TextUnformatted(st.last);
    } else {
        ImGui::Text("%s %d   %s %d:%02d", dcp::Tr("Files sent:"), st.downloads, dcp::Tr("Stops in"), st.seconds_left / 60,
                    st.seconds_left % 60);
    }
    ImGui::TextDisabled("%s", dcp::Tr("Opens on a phone on the same Wi-Fi as the Switch. A: stop"));
    ImGui::PopTextWrapPos();
    ImGui::End();
}
#endif

#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)


ImTextureData* IllustratedMenuTexture() {
    static ImTextureData* const texture=[]() -> ImTextureData* {
        DcpPng::Image image;
        if (!DcpPng::DecodeRgba(dcp_illustrated_menu, size_t(dcp_illustrated_end-dcp_illustrated_menu),image)) return nullptr;
        auto* t=IM_NEW(ImTextureData)();
        t->Create(ImTextureFormat_RGBA32,image.width,image.height);
        std::memcpy(t->GetPixels(),image.rgba.data(),image.rgba.size());
        ImGui::RegisterUserTexture(t);
        return t;
    }();
    return texture;
}

const char* EmptyFriendsMessage(const RuntimeOnlineSocial& social) {
    if (!social.enabled) return dcp::Tr("Turn Online play On, then restart the game.");
    if (social.link == RUNTIME_ONLINE_LINK_UNREACHABLE)
        return dcp::Tr("Cannot reach the online service right now.");
    if (social.link != RUNTIME_ONLINE_LINK_UP)
        return dcp::Tr("Connecting to the online service...");
    if (!social.fetched) return dcp::Tr("Loading friends...");
    return dcp::Tr(state.friend_section == FriendSection::Requests ? "No pending requests." : "No friends yet.");
}

void DrawIllustratedMenu(ImTextureData* texture,const CheatRows& cheats,const DcpOptions::PageList& pages,
                         int page_index,float em,const ImVec4& accent,const ImVec4& focus) {
    const ImVec2 screen=ImGui::GetIO().DisplaySize;
    const float scale=std::min(screen.x/1536.f,screen.y/864.f);
    const ImVec2 offset((screen.x-1536*scale)*.5f,(screen.y-864*scale)*.5f);
    const auto point=[&](float x,float y) { return ImVec2(offset.x+x*scale,offset.y+y*scale); };
    auto* bg=ImGui::GetBackgroundDrawList();
    bg->AddRectFilled({0,0},screen,IM_COL32(16,11,9,255));
    bg->AddImage(texture->GetTexRef(),offset,point(1536,864));
    // Sample the empty interior at the same height to cover the baked lettering.
    bg->AddImage(texture->GetTexRef(),point(710,66),point(825,120),
                 {696.f/1536.f,66.f/864.f},{708.f/1536.f,120.f/864.f});
    const char* heading=dcp::Tr(DcpOptions::PageName(pages.pages[page_index]));
    auto* font=ImGui::GetFont();
    const float heading_size=29.f*scale*std::min(1.f,760.f*scale/std::max(1.f,font->CalcTextSizeA(29.f*scale,FLT_MAX,0.f,heading).x));
    const auto title_size=font->CalcTextSizeA(heading_size,FLT_MAX,0.f,heading);
    bg->AddText(font,heading_size,
                {point(768,92).x-title_size.x*.5f,point(768,92).y-title_size.y*.5f},
                IM_COL32(229,219,204,255),heading);
    // Keep the original frame, help separator and controller artwork.
    const ImU32 panel=IM_COL32(31,23,22,255);
    bg->AddRectFilled(point(339,159),point(1198,216),panel);
    // The source illustration has a fixed gold glint under its baked Trophy tab.
    // Cover only that glint with an adjacent unlit section of the same gold rule.
    bg->AddImage(texture->GetTexRef(),point(440,216),point(520,241),
                 {560.f/1536.f,216.f/864.f},{640.f/1536.f,241.f/864.f});
    bg->AddRectFilled(point(336,243),point(1199,602),panel);
    bg->AddRectFilled(point(345,624),point(1168,696),panel);
    const Page page=state.page;
    const auto rows=RowsOf(page,cheats);
    const bool nested = HasSections(page);
    if (nested || std::string_view(NxUiText("ko","en","ja")) != "ko") {
        // Replace baked Korean footer text when needed, leaving the frame intact.
        bg->AddImage(texture->GetTexRef(),point(487,790),point(1049,833),
                     {494.f/1536.f,790.f/864.f},{500.f/1536.f,833.f/864.f});
        const RowRef* chosen = rows.empty() ? nullptr : &rows[size_t(std::clamp(state.row,0,int(rows.size())-1))];
        const DcpOptions::OnlineRow* friend_row = page==Page::Friends && chosen && chosen->kind==Kind::Online &&
            chosen->index<online_rows.size() && online_rows[chosen->index].removable ? &online_rows[chosen->index] : nullptr;
        if (friend_row)
            DrawFriendFooter(bg,point(768,812),scale,friend_row->action==DcpOptions::OnlineAction::SendNote);
        else if (nested) DrawSectionFooter(bg,point(768,812),scale);
        else DrawLocalizedMainFooter(bg,point(768,812),scale);
    }
    const int visible = page==Page::Rankings ? 7 : 5;
    const float pitch = nested ? 58.f : page==Page::Rankings ? 49.f : 65.f;
    state.row=std::clamp(state.row,0,std::max(0,int(rows.size())-1));
    state.first=dcp::menu::ScrollToShow(state.row,state.first,visible,int(rows.size()));
    ImGui::SetNextWindowPos(point(339,159),ImGuiCond_Always);
    const float width=856*scale;
    ImGui::SetNextWindowSize({width,548*scale},ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0.f);
    const auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoMove|
                     ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoNav|ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("##illustrated_settings",nullptr,flags)) {
        ImGui::SetCursorScreenPos(point(341,175));
        DrawGoldTabs(pages,page_index,em);
        if (nested) {
            ImGui::SetCursorScreenPos(point(341,249));
            DrawSectionTabs(em);
        }
        ImGui::SetCursorScreenPos(point(341,nested ? 298 : 254));
        note_line_width=width-em;
        if (page==Page::Trophies) {
            // Reclaim the unused help panel for large artwork on this read-only page.
            bg->AddRectFilled(point(336,243),point(1199,696),panel);
            DrawLocalTrophies(em,416*scale);
            ImGui::SetCursorScreenPos(point(372,674));
            ImGui::TextColored(accent,"%s",NxUiText("좌우 버튼으로 페이지를 넘깁니다.","Left / Right: change page","左右でページを切り替えます。"));
        } else {
            if (rows.empty()) {
                // SetCursorScreenPos needs a submitted item even when there are no
                // Selectables. Draw-list text alone does not register layout bounds.
                ImGui::Dummy(ImVec2(0.f, visible*pitch*scale));
                if (page == Page::Friends) {
                    const char* message = EmptyFriendsMessage(online_social);
                    const float fs = 25.f*scale;
                    const ImVec2 size = font->CalcTextSizeA(fs, FLT_MAX, 0.f, message);
                    const ImVec2 center = point(768,416);
                    ImGui::GetWindowDrawList()->AddText(font,fs,
                        {center.x-size.x*.5f,center.y-size.y*.5f},kMenuIvory,message);
                }
            } else {
                DrawRows(rows,visible,cheats,accent,focus,em,pitch*scale-ImGui::GetStyle().ItemSpacing.y);
            }
            // The illustrated frame has room for two lines. Keep notices and real
            // messages, but never append page boilerplate or a restart reminder.
            std::string help = rows.empty() ? std::string{} : Help(rows[size_t(state.row)], cheats);
            std::string notice;
            if (!state.status.empty()) notice = dcp::Tr(state.status);
            else if ((page == Page::Online || page == Page::Friends) && online_social.notice[0])
                notice = TranslateLines(online_social.notice);
            else if (page == Page::Online && online_social.enabled &&
                     online_social.link == RUNTIME_ONLINE_LINK_UNREACHABLE)
                notice = dcp::Tr("Cannot reach the online service right now.");
            const float fs = 23*scale;
            const float span = 785*scale;
            const auto wrap = [&](const std::string& text) {
                return WrapLines(text, span*ImGui::GetFontSize()/fs);
            };
            auto lines = wrap(help);
            if (!notice.empty()) {
                auto status = wrap(notice);
                if (status.size() == 1 && lines.size() == 1 && !help.empty()) {
                    lines.push_back(status.front());
                } else if (!help.empty() && status.size()==1) {
                    lines.insert(lines.begin(),status.front());
                } else lines = std::move(status);
            }
            // Long translated diagnostics are paged in pairs instead of clipped.
            const size_t first = lines.size() > 2 ?
                2*(size_t(ImGui::GetTime()/6.0)%((lines.size()+1)/2)) : 0;
            const size_t count = std::min(size_t(2),lines.size()-first);
            auto* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(point(366,624),point(1167,696),true);
            for (size_t i=0; i<count; ++i) {
                const char* line = lines[first+i].c_str();
                const float w = font->CalcTextSizeA(fs,FLT_MAX,0.f,line).x;
                const float size = w > span ? fs*span/w : fs;
                dl->AddText(font,size,point(372,(count==1 ? 646.f : 631.f)+30.f*i),
                            ImGui::GetColorU32(kHelpText),line);
            }
            dl->PopClipRect();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    DrawLogShare(width,em);
    DrawRuneChart(em);
    DrawManualPage(em);
    DrawCredits(em);
    DrawSwitchLeaderboard(em);
    DrawGift(em);
    if (multiplayer_room_open) DrawMultiplayerRoom();
}
#endif

void Draw(const CheatRows& cheats, const DcpOptions::PageList& pages, int page_index, float em, float scales) {
    const ImGuiIO& io = ImGui::GetIO();
    const ImGuiStyle& style = ImGui::GetStyle();
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    const ImVec4 accent(0.96f, 0.79f, 0.46f, 1.0f);
#else
    const ImVec4 accent(dcp::kAccentRed / 255.0f, dcp::kAccentGreen / 255.0f, dcp::kAccentBlue / 255.0f, 1.0f);
#endif
    const ImVec4 focus(accent.x, accent.y, accent.z, 0.38f);

    float width = std::min(em * kWidthEm, io.DisplaySize.x - em * 2.0f);
    float vertical_margin = em * 2.0f;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    // Artwork is independent of the active UI locale.
    if (!state.chat_only) {
        if (auto* texture=IllustratedMenuTexture()) {
            DrawIllustratedMenu(texture,cheats,pages,page_index,em,accent,focus);
            return;
        }
    }
    ImTextureData* dragon_frame = !state.chat_only ? DragonFrameTexture() : nullptr;
    if (dragon_frame) {
        width = io.DisplaySize.x * 0.72f;
        vertical_margin = std::max(vertical_margin, io.DisplaySize.y * 0.26f);
    }
#endif
    const float wrap_width = width - em * 2.0f;
    float help_indent = 0.0f;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    if (!state.chat_only) help_indent = em * 3.15f;
#endif
    const Page page = state.page;
#ifdef DCP_SWITCH_OPENGL_ONLY
    note_line_width = wrap_width;
#endif

    float note_capacity = 0.0f, help_capacity = 0.0f;
    size_t max_rows = 0;
    for (size_t i = 0; i < pages.count; ++i) {
        const Page candidate = pages.pages[i];
        const std::vector<RowRef> rows = RowsOf(candidate, cheats);
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        // PS4NX: the Help tab's long list scrolls; it must not make every tab as tall as the screen.
        if (candidate != Page::Help)
#endif
        max_rows = std::max(max_rows, rows.size());
        note_capacity = std::max(note_capacity, WrappedHeight(NoteOf(candidate, cheats), wrap_width));
        for (const RowRef& row : rows) {
            help_capacity = std::max(help_capacity, WrappedHeight(Help(row, cheats), wrap_width-help_indent));
        }
    }
    note_capacity += em * 0.2f;
    help_capacity += em * 0.2f;

    ImGui::PushFont(nullptr, em * 1.2f / scales);
    const float title_height = ImGui::GetTextLineHeightWithSpacing();
    ImGui::PopFont();
    const float line = ImGui::GetTextLineHeightWithSpacing();
    const float separator = style.ItemSpacing.y * 2.0f + 1.0f;
    const float row_height = RowHeight(em);
    float section_height = 0.f;
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    if (HasSections(page)) section_height=line;
#endif
    const float chrome = section_height + em * 0.8f * 2.0f + title_height + line + separator + note_capacity + separator +
                         help_capacity + line * (kFooterOptionalLines + 1.0f);
    const int fit = int((io.DisplaySize.y - vertical_margin - chrome) / (row_height + style.ItemSpacing.y));
    const int visible = std::clamp(fit, kMinVisibleRows, int(max_rows));
    const float height = chrome + float(visible) * row_height + style.ItemSpacing.y * float(visible - 1);

    const std::vector<RowRef> rows = RowsOf(page, cheats);
    state.row = std::clamp(state.row, 0, std::max(int(rows.size()) - 1, 0));
    state.first = dcp::menu::ScrollToShow(state.row, state.first, visible, int(rows.size()));

    ImVec4 panel = kPanel;
#ifdef DCP_SWITCH_OPENGL_ONLY
    if (state.chat_only) {
        panel.w = 0.80f; // the game shows around and through the chat window
    } else {
    static ImTextureData* background = nullptr;
    static bool background_failed = false;
    if (!background && !background_failed) {
        DcpPng::Image image;
        if (DcpPng::DecodeRgba(dcp_options_bg_png, size_t(dcp_options_bg_png_end - dcp_options_bg_png), image)) {
            background = IM_NEW(ImTextureData)();
            background->Create(ImTextureFormat_RGBA32, image.width, image.height);
            std::memcpy(background->GetPixels(), image.rgba.data(), image.rgba.size());
            ImGui::RegisterUserTexture(background);
        } else {
            background_failed = true;
        }
    }
    if (background) {
        // Cover the screen, keeping the picture's shape.
        const float sw = io.DisplaySize.x, sh = io.DisplaySize.y;
        const float iw = float(background->Width), ih = float(background->Height);
        const float scale = std::max(sw / iw, sh / ih);
        const ImVec2 size(iw * scale, ih * scale), at((sw - size.x) * 0.5f, (sh - size.y) * 0.5f);
        ImGui::GetBackgroundDrawList()->AddImage(background->GetTexRef(), at, ImVec2(at.x + size.x, at.y + size.y));
#ifdef __SWITCH__
        panel = ImVec4(0.035f, 0.037f, 0.064f, 0.84f);
#else
        panel.w = 0.51f;
#endif
    } else {
        ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, ImGui::GetColorU32(kShade));
    }
    }
#else
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, ImGui::GetColorU32(kShade));
#endif
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
    if (!state.focused) {
        state.focused = true;
        ImGui::SetNextWindowFocus();
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, panel);
    ImGui::PushStyleColor(ImGuiCol_Border, accent);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, focus);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, focus);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em * 1.0f, em * 0.8f));
#ifdef __SWITCH__
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f); // the game-style frame is drawn instead
#else
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
#endif
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                       ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##dcp_options_menu", nullptr, flags)) {
        ImGui::PushFont(nullptr, em * 1.2f / scales);
        const char* title = state.chat_only ? dcp::Tr("Chat") : dcp::Tr(DcpOptions::kTitle);
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (!state.chat_only) {
            const ImVec2 at=ImGui::GetCursorScreenPos(), size=ImGui::CalcTextSize(title);
            const float cx=at.x + ImGui::GetContentRegionAvail().x*0.5f, cy=at.y+size.y*0.53f;
            auto* dl=ImGui::GetWindowDrawList();
            for (float side : {-1.0f,1.0f}) {
                const float x=cx+side*(size.x*0.5f+em*0.9f);
                MenuDiamond(dl,{x,cy},em*0.16f);
                dl->AddLine({x+side*em*0.18f,cy},{x+side*em*2.9f,cy},kMenuRule);
            }
            ImGui::SetCursorScreenPos({cx-size.x*0.5f,at.y});
        }
#endif
        ImGui::TextColored(accent, "%s", title);
        ImGui::PopFont();
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (!state.chat_only) DrawGoldTabs(pages, page_index, em);
        if (HasSections(page)) DrawSectionTabs(em);
#else
        if (!state.chat_only) DrawTabs(pages, page_index, accent, em);
#endif
        ImGui::Separator();
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if(page==Page::Trophies) {
            const float body=std::max(em*8.8f,ImGui::GetContentRegionAvail().y-line-style.ItemSpacing.y);
            DrawLocalTrophies(em,body);
            const char* hint="좌우  페이지 전환     L / R  탭 전환     B  닫기";
            ImGui::TextColored(accent,"%s",hint);
        } else
#endif
        {
        DrawRows(rows, visible, cheats, accent, focus, em);
        if (visible > int(rows.size())) {
            ImGui::Dummy(ImVec2(0.0f, float(visible - int(rows.size())) * (row_height + style.ItemSpacing.y)));
        }
        DrawWrapped(NoteOf(page, cheats), note_capacity);
        ImGui::Separator();
        const std::string help = rows.empty() ? std::string() : Help(rows[size_t(state.row)], cheats);
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
        if (help_indent > 0 && !rows.empty()) {
            auto* dl=ImGui::GetWindowDrawList();
            const ImVec2 at=ImGui::GetCursorScreenPos();
            const float badge=std::min(em*2.3f, help_capacity);
            MenuPlate(dl, {at.x,at.y}, {at.x+badge,at.y+badge});
            DrawMenuIcon(dl,IconForRow(rows[size_t(state.row)]),{at.x+badge*0.5f,at.y+badge*0.5f},badge*0.29f);
        }
#endif
        if (help_indent > 0) ImGui::Indent(help_indent);
        DrawWrapped(help, help_capacity);
        if (help_indent > 0) ImGui::Unindent(help_indent);
        DrawFooter(accent, line);
        }
#ifdef __SWITCH__
        const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
#ifdef DCP_SWITCH_OPENGL_ONLY
        DrawDragonGameFrame(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), em, dragon_frame);
#else
        DrawGameFrame(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), em);
#endif
#endif
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(4);
#ifdef __SWITCH__
    DrawLogShare(width, em);
    DrawRuneChart(em);
    DrawManualPage(em);
    DrawCredits(em);
#if defined(DCP_SWITCH_OPENGL_ONLY)
    DrawSwitchLeaderboard(em);
    DrawGift(em);
    if (multiplayer_room_open) DrawMultiplayerRoom();
#endif
#endif
}

} // namespace

#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
void DrawTrophyNotice(int id, float elapsed) {
    const auto screen=ImGui::GetIO().DisplaySize;
    if(screen.x<1 || screen.y<1) return;
    const float k=screen.y/720.f;
    const float a=std::clamp(std::min(elapsed/.22f,(4.f-elapsed)/.45f),0.f,1.f);
    if(a<=0) return;
    const float w=std::min(screen.x*.58f,410.f*k), h=100.f*k;
    const float x=screen.x-w-20.f*k+(1.f-a)*36.f*k, y=22.f*k;
    auto* d=ImGui::GetForegroundDrawList();
    auto c=[a](int r,int g,int b,int alpha=255){return IM_COL32(r,g,b,int(alpha*a));};
    const auto* entry=BoardTrophyById(id);
    const int grade=entry?entry->grade:0;
    const int rgb[5][3]={{220,220,220},{167,220,239},{233,196,93},{197,203,215},{199,140,94}};
    const ImU32 tint=c(rgb[grade][0],rgb[grade][1],rgb[grade][2]);
    const char* grades[]={"트로피","플래티넘 트로피","골드 트로피","실버 트로피","브론즈 트로피"};
    const char* name=entry?entry->name:"새로운 트로피";
    d->AddRectFilled({x+3*k,y+4*k},{x+w+3*k,y+h+4*k},c(0,0,0,105),8*k);
    d->AddRectFilled({x,y},{x+w,y+h},c(19,23,32,242),8*k);
    d->AddRect({x,y},{x+w,y+h},c(192,167,120,210),8*k,0,1.4f*k);
    d->AddRectFilled({x+1*k,y+12*k},{x+4*k,y+h-12*k},tint,1*k);
    const float side=72*k, ix=x+13*k, iy=y+14*k;
    d->AddRectFilled({ix,iy},{ix+side,iy+side},c(47,52,65,230),5*k);
    if(auto* icon=BoardTrophyIcon(id)) {
        const float fit=side/std::max(icon->Width,icon->Height);
        const float iw=icon->Width*fit, ih=icon->Height*fit;
        d->AddImage(icon->GetTexRef(),{ix+(side-iw)*.5f,iy+(side-ih)*.5f},{ix+(side+iw)*.5f,iy+(side+ih)*.5f},{0,0},{1,1},c(255,255,255));
    } else {
        const float cx=ix+side*.5f, cy=iy+side*.43f;
        d->AddQuadFilled({cx-15*k,cy-15*k},{cx+15*k,cy-15*k},{cx+8*k,cy+10*k},{cx-8*k,cy+10*k},tint);
        d->AddCircle({cx-15*k,cy-7*k},9*k,tint,16,2*k);
        d->AddCircle({cx+15*k,cy-7*k},9*k,tint,16,2*k);
        d->AddRectFilled({cx-3*k,cy+8*k},{cx+3*k,cy+23*k},tint);
        d->AddRectFilled({cx-13*k,cy+22*k},{cx+13*k,cy+27*k},tint,2*k);
    }
    auto* font=ImGui::GetFont();
    const float tx=ix+side+13*k, avail=x+w-12*k-tx;
    float fs=22*k;
    while(fs>12*k && font->CalcTextSizeA(fs,FLT_MAX,0,name).x>avail) fs-=k;
    const ImVec4 clip(tx,y,x+w-8*k,y+h);
    d->AddText(font,15*k,{tx,y+11*k},c(222,226,235),"트로피를 획득했습니다!",nullptr,0,&clip);
    d->AddText(font,fs,{tx,y+34*k},c(255,250,239),name,nullptr,0,&clip);
    d->AddText(font,15*k,{tx,y+70*k},tint,grades[grade],nullptr,0,&clip);
}
#endif

void Reset() {
#if defined(__SWITCH__) && defined(DCP_SWITCH_OPENGL_ONLY)
    multiplayer_room_open = false;
    transfer_warning_open = false;
    ResetSwitchLeaderboard();
    ResetGift();
#endif
    state = {};
    online_page = {};
    online_rows = DcpOptions::OnlineRowsOf(online_page);
}

void ResetChat() {
    Reset();
#ifdef DCP_SWITCH_OPENGL_ONLY
    state.chat_only = true;
    state.page = Page::Room;
#endif
}

bool ChatOnly() { return state.chat_only; }

Result Frame(const CheatRows& cheats) {
    const ImGuiIO& io = ImGui::GetIO();
    const ImGuiStyle& style = ImGui::GetStyle();
    const float scales = std::max(style.FontScaleMain * style.FontScaleDpi, 0.01f);
    const float em = std::max(ImGui::GetFontSize(), io.DisplaySize.y * kFontShareOfHeight);
    DcpOptions::PageList pages = DcpOptions::VisiblePages(cheats.online_play());
#ifdef DCP_SWITCH_OPENGL_ONLY
    if (state.chat_only) {
        pages = {};
        pages.pages[pages.count++] = Page::Room;
    }
#endif
    const int recovered = DcpOptions::RecoverPage(pages, state.page);
    if (pages.pages[size_t(recovered)] != state.page) {
        SelectPage(pages.pages[size_t(recovered)]);
    }
    const int row_count = int(RowsOf(state.page, cheats).size());
    if (HandleInput(cheats, pages, recovered, row_count)) {
#ifdef DCP_SWITCH_OPENGL_ONLY
        if (state.chat_only && state.chat_return) { // back to the Online tab's Chat row
            state.chat_only = false;
            state.chat_return = false;
            SelectPage(Page::Online);
            const std::vector<RowRef> online = RowsOf(Page::Online, cheats);
            for (size_t i = 0; i < online.size(); ++i)
                if (online[i].kind == Kind::Chat) state.row = int(i);
            return Result::Stay;
        }
#endif
        return Result::Close;
    }
    if (state.page == Page::Online
#ifdef DCP_SWITCH_OPENGL_ONLY
        || state.page == Page::Friends || state.page == Page::Lobby
#endif
    ) {
        runtime_online_page_update(&online_page);
#ifdef DCP_SWITCH_OPENGL_ONLY
        // Input was handled using the old visible ordering. Keep that selected friend by
        // account ID across presence refreshes, rather than silently selecting a different row.
        std::string selected_friend;
        DcpOptions::OnlineAction selected_friend_action = DcpOptions::OnlineAction::None;
        bool selected_confirmed_friend = false;
        if (state.page == Page::Friends) {
            int ordinal = 0;
            for (const auto& row : online_rows) {
                if (!VisibleFriend(row)) continue;
                if (ordinal++ == state.row) {
                    selected_friend = row.account;
                    selected_friend_action = row.action;
                    selected_confirmed_friend = row.removable;
                    break;
                }
            }
        }
        runtime_online_social_update(&online_social, 1);
        online_rows = SwitchOnlineRows(online_page, online_social);
        if (state.page == Page::Friends && !selected_friend.empty()) {
            int ordinal = 0;
            for (const auto& row : online_rows) {
                if (!VisibleFriend(row)) continue;
                if (row.account == selected_friend && row.removable == selected_confirmed_friend &&
                    (selected_confirmed_friend || row.action == selected_friend_action)) {
                    state.row = ordinal;
                    break;
                }
                ++ordinal;
            }
        }
#else
        online_rows = DcpOptions::OnlineRowsOf(online_page);
#endif
    }
#ifdef DCP_SWITCH_OPENGL_ONLY
    else {
        runtime_online_social_update(nullptr, 0); // leaving the page closes its lobby link
    }
#endif
    ImGui::PushFont(nullptr, em / scales);
    Draw(cheats, pages, DcpOptions::PageIndex(pages, state.page), em, scales);
    ImGui::PopFont();
    return Result::Stay;
}

bool TrackChord(uint32_t pad, int sdl_button, bool down) {
    if (sdl_button < 0 || sdl_button >= 32) {
        return false;
    }
    PadChord& chord = pad_chords[pad];
    const uint32_t bit = 1u << sdl_button;
    chord.buttons = down ? chord.buttons | bit : chord.buttons & ~bit;
    return chord.chord.Poll(chord.buttons);
}

void ForgetPad(uint32_t pad) {
    pad_chords.erase(pad);
}

} // namespace DcpOptionsUi
