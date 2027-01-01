// 슈퍼로봇대전 64 (N64, 1999, 일본판)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <set>
#include "recomp.h"
#include "librecomp/game.hpp"
#include "librecomp/addresses.hpp"
#include "../../src/game.hpp"
#include "../../src/plat.hpp"
#include "../../src/module_loader.hpp"
#include "../../src/live.hpp"
// 상주 본체(0x80076610)가 장면마다 롬에서 구역 하나를 0x801C2600(또는 0x801C4500, 0x80400000)에 읽어 온다
extern const uint32_t ob_game_main_lo = 0x80076610, ob_game_main_hi = 0x800D1240, ob_game_main_size = 0x5AC30, ob_game_stub_lo = 0, ob_game_stub_hi = 0, ob_game_pi_dev = 0, ob_game_pi_queue = 0;
extern const bool ob_game_drainer = false, live_preempt = true;
extern const GameInfo game = {"srw64", "srw64", "슈퍼로봇대전 64", "SUPER ROBOT WARS 64", "NS4J", 0x80076610, 0x50, 0x4F300, 0xE20, 0x800C4910, 0, 0, 0, (int)recomp::SaveType::Sram, 0, 0,
    0x0008, 0x0002, 0x2000, 0x2000, 2, "SRW64"};      // X = C위, Y = C왼쪽, ZL·ZR = Z
// ---- 한글판의 글자 자리 -------------------------------------------------------------------------------
// 화면 글은 0x8015CB00에 있는 52바이트짜리 글 60개로 그린다: 문장 번호, 종류(1 바닥 글, 2 위에 뜨는 글, 3 둘 다), 자리, 글자 20개까지. 글자는 원판 기준으로 반각 8점, 전각 14점을 차지한다.
// 한글 패치는 글만 바꾸고 자리는 그대로 두어서, 일본어보다 길어진 글이 옆 글이나 창 끝을 덮고, 8점 간격으로 한 글자씩 놓는 이름 칸에서는 14점짜리 한글이 서로 겹친다. 그릴 때 자리와 폭을 다시 잡는다
static constexpr uint32_t OBJ = 0x8015CB00, OBJS = 60, LEN = 20, MAXN = 48, STRINGS = 0x1A34980, NAME_KANA = 5247, NAME_KO = 5328, NAME_BLANK = 5449, KEY_ROW = 5233, KEY_LABEL = 5232, HANGUL = 315;
struct Text { bool live, moved, fixed, raw; int kind, id, x, y, n; uint16_t c[MAXN]; float gx[MAXN], gw[MAXN], l, r; };      // moved 자리를 바꿔 그린다, fixed 자리가 정해졌다, raw 글을 다 알 수 없어 게임에 맡긴다, l·r 잉크가 있는 처음과 끝
static Text text[OBJS]; static bool korean; static uint16_t name_glyph[0x28];
static std::vector<uint16_t> confirm_short;           // 5241 "이렇게 하면 되겠습니까?"는 창보다 길다. 같은 뜻의 짧은 문장 5213 "이렇게 합니까?"로 그린다
static constexpr uint16_t LABEL[5] = {0, 0x83D, 0xA1F, 0, 0};          // "한글"
struct Edge { uint16_t id; int16_t y, dx, room; };         // 창이 좁거나 자리를 옮겨야 하는 글: 세로 자리(0 = 아무 데나), 옮길 거리, 쓸 수 있는 폭
static const Edge edges[] = {
#include "edges.inl"
};
static bool notice(int id) { return (id >= 424 && id <= 457) || (id >= 460 && id <= 471) || id == 481 || id == 482; }         // 가운데 창에 한두 토막씩 이어 붙이는 알림
// 원래 한 문장을 둘로 나눠 이어 놓은 글: 앞 토막에 바로 붙이고, 넘치면 두 토막의 폭을 함께 줄인다
struct Join { uint16_t a, b; int16_t right; };
static const Join joins[] = {{5558, 5559, 296}, {5561, 5562, 296}, {5563, 5564, 296}};
// 글 칸(20글자)보다 긴 번역문은 칸에 다 들어가지 않는다. 그런 글은 롬에 있는 문장을 직접 읽는다
static bool full_text(Text& t) {
    const auto rom = recomp::get_rom(); auto w = [&](uint32_t a) { return a + 4 <= rom.size() ? (uint32_t)rom[a] << 24 | rom[a + 1] << 16 | rom[a + 2] << 8 | rom[a + 3] : 0u; };
    if (t.id <= 0 || (uint32_t)t.id >= w(STRINGS)) return false; const uint32_t o = STRINGS + w(STRINGS + 4 + t.id * 8) + 8; uint16_t c[MAXN]; int n = 0;
    for (; n < (int)MAXN && o + n * 2 + 2 <= rom.size(); n++) { c[n] = rom[o + n * 2] << 8 | rom[o + n * 2 + 1]; if (c[n] >= 0xFFFD && c[n] != 0xFFFE) break; }
    if (n <= t.n || memcmp(c, t.c, t.n * 2)) return false; memcpy(t.c, c, n * 2); t.n = n; return true;
}
static float adv(uint16_t c) { return c < HANGUL ? 8.f : 14.f; }
static void ends(Text& t) { t.l = 1e9f; t.r = -1e9f; for (int i = 0; i < t.n; i++) if (t.c[i] && t.c[i] != 0xFFFE) { const float s = t.gw[i] / adv(t.c[i]); t.l = std::min(t.l, t.gx[i] + s); t.r = std::max(t.r, t.gx[i] + t.gw[i] - s * (t.c[i] < HANGUL ? 1 : 1.5f)); } }
// 한 줄을 x부터 room 안에 넣는다. 들어가면 원래 간격 그대로, 넘치면 글자 사이와 빈칸을 줄이고, 그래도 넘치면 글자 폭을 줄인다
static void put(Text& t, int a, int b, float x, float room) {
    float full = 0, tight = 0; for (int i = a; i < b; i++) { full += adv(t.c[i]); tight += !t.c[i] ? 6.f : t.c[i] < HANGUL ? 8.f : 13.f; }
    while (b > a && !t.c[b - 1]) { b--; full -= 8; tight -= 6; }
    const float k = full <= room + 1 ? -1 : std::min(1.f, room / std::max(tight, 1.f));
    for (int i = a; i < b; i++) { const float w = k < 0 ? adv(t.c[i]) : (!t.c[i] ? 6.f : t.c[i] < HANGUL ? 8.f : 13.f) * k; t.gx[i] = x; t.gw[i] = k < 0 ? w : adv(t.c[i]) * k; x += w; }
}
static void put_lines(Text& t, float x, float right) { for (int a = 0, i = 0; i <= t.n; i++) if (i == t.n || t.c[i] == 0xFFFE) { put(t, a, i, x, right - x); a = i + 1; } ends(t); }
// 글자끼리 실제로 겹치는가 ("제  화" 사이에 숫자를 끼우는 것처럼 빈칸에 들어가는 글이나, 같은 자리에 같은 글자를 한 번 더 그리는 것은 겹친 것이 아니다)
static bool hit(const Text& a, const Text& b) { for (int i = 0; i < a.n; i++) if (a.c[i] && a.c[i] != 0xFFFE) for (int j = 0; j < b.n; j++) if (b.c[j] && b.c[j] != 0xFFFE && !(a.c[i] == b.c[j] && fabsf(a.gx[i] - b.gx[j]) < 1) && a.gx[i] + a.gw[i] - 2 > b.gx[j] + 1 && b.gx[j] + b.gw[j] - 2 > a.gx[i] + 1) return true; return false; }
static void layout(uint8_t* rdram) {
    Text* row[OBJS]; int n = 0;
    for (uint32_t i = 0; i < OBJS; i++) { Text& t = text[i]; const gpr o = (int32_t)(OBJ + i * 52); const int k = MEM_B(2, o); t.live = k >= 1 && k <= 3; t.kind = k; t.moved = t.fixed = t.raw = false; if (!t.live) continue;
        t.id = MEM_HU(0, o); t.x = MEM_W(4, o); t.y = MEM_W(8, o); t.n = 0; for (uint32_t j = 0; j < LEN; j++) { const uint16_t c = MEM_HU(12 + j * 2, o); if (c >= 0xFFFD && c != 0xFFFE) break; t.c[t.n++] = c; }
        if (t.n >= (int)LEN - 1 && !full_text(t)) t.raw = t.n == LEN;
        put_lines(t, (float)t.x, 1e6f); row[n++] = &t; }
    std::sort(row, row + n, [](const Text* a, const Text* b) { return a->y != b->y ? a->y < b->y : a->x < b->x; });
    // 이름: 한 글자짜리 글이 8점 간격으로 이어진다. 이어진 묶음을 한 줄로 보고 그 칸 안에 다시 놓는다
    for (int a = 0; a < n;) { auto letter = [](const Text* t) { return t->id >= (int)NAME_KANA && t->id <= (int)NAME_BLANK && t->n <= 1; };
        if (!letter(row[a])) { a++; continue; }
        int b = a + 1; bool ko = row[a]->n && row[a]->c[0] >= HANGUL; while (b < n && letter(row[b]) && row[b]->y == row[a]->y && row[b]->x == row[b - 1]->x + 8) { ko |= row[b]->n && row[b]->c[0] >= HANGUL; b++; }
        if (ko) { int last = b; while (last > a && (!row[last - 1]->n || !row[last - 1]->c[0])) last--;
            const bool more = b < n && letter(row[b]) && row[b]->y == row[a]->y;            // 이름·성은 일곱 칸, 마지막 묶음(애칭)은 다섯 칸이다
            float full = 0, x = (float)row[a]->x; const float room = std::max((b - a) * 8.f + 2, more ? std::min(58.f, row[b]->x - x - 6) : 42.f); for (int i = a; i < last; i++) full += !row[i]->n || row[i]->c[0] < HANGUL ? 8.f : 13.f;
            const float k = std::min(1.f, room / full);
            for (int i = a; i < b; i++) { Text& t = *row[i]; const uint16_t c = t.n ? t.c[0] : 0; const float w = (c < HANGUL ? 8.f : 13.f) * k; t.moved = t.fixed = true; t.gx[0] = x; t.gw[0] = adv(c) * k; x += i < last ? w : std::min(8.f, std::max(0.f, (row[a]->x + room - x) / (b - i))); ends(t); } }
        a = b; }
    for (int i = 0; i + 1 < n; i++) for (const Join& e : joins) { Text &a = *row[i], &b = *row[i + 1]; if (a.id != e.a || b.id != e.b || a.y != b.y) continue;
        float full = 0, x = (float)a.x; for (const Text* t : {&a, &b}) for (int j = 0; j < t->n; j++) full += adv(t->c[j]); const float k = std::min(1.f, (e.right - x) / full);
        for (Text* t : {&a, &b}) { for (int j = 0; j < t->n; j++) { t->gx[j] = x; t->gw[j] = adv(t->c[j]) * k; x += t->gw[j]; } t->moved = t->fixed = true; ends(*t); } }
    // 알림: 한 줄의 토막들을 이어서 창(30~290) 가운데에 놓는다
    for (int a = 0, b; a < n; a = b) { b = a + 1; if (!notice(row[a]->id)) continue; while (b < n && notice(row[b]->id) && row[b]->y == row[a]->y) b++;
        float full = (b - a - 1) * 7.f; for (int i = a; i < b; i++) { Text& t = *row[i]; if (i > a && t.id == 441 && row[i - 1]->id == 440) t.n = 0, full -= 7;     // 앞 토막이 "…복구하십시오"로 이미 끝난 문장이다
            if (i > a && t.id == 438 && t.n && t.c[0] == 0xD0) t.c[0] = 0; for (int j = 0; j < t.n; j++) full += adv(t.c[j]); }
        const float k = std::min(1.f, 248 / full); float x = 160 - full * k / 2; for (int i = a; i < b; i++) { Text& t = *row[i]; for (int j = 0; j < t.n; j++) { t.gx[j] = x; t.gw[j] = adv(t.c[j]) * k; x += t.gw[j]; } if (t.n) x += 7 * k; t.moved = t.fixed = true; ends(t); } }
    for (int i = 0; i < n; i++) { Text& t = *row[i]; if (t.fixed) continue;
        if (t.id >= (int)KEY_ROW && t.id < (int)KEY_ROW + 6) { t.moved = t.fixed = true;          // 글자판: 반각 칸에 잘려 들어간 한글을 온전한 글자로 바꾸고 칸을 10점으로 벌린다
            for (int j = 0; j < t.n; j++) { const float cell = t.x + j / 7 * 56 + j % 7 * 10.f; if (t.c[j] >= 0x25 && t.c[j] < 0x25 + 0x28) { t.c[j] = name_glyph[t.c[j] - 0x25]; t.gx[j] = cell - .5f; t.gw[j] = 11; } else t.gx[j] = cell + 1; } ends(t); }
        else if (t.id == 5241 && !confirm_short.empty()) { t.n = std::min<int>(t.n, (int)confirm_short.size()); std::copy_n(confirm_short.begin(), t.n, t.c); t.moved = t.fixed = true; put_lines(t, (float)t.x, 1e6f); }
        else if (t.id == (int)KEY_LABEL) { for (int j = 0; j < t.n && j < 5; j++) t.c[j] = LABEL[j]; t.moved = t.fixed = true; put_lines(t, t.x + 2.f, 1e6f); }
        else if (t.id == 1002 && t.r > t.x + 211) { int a = t.n; while (a > 0 && t.c[a - 1]) a--; const float x = t.gx[a] - 3, k = (t.x + 211 - x) / (t.gx[t.n - 1] + t.gw[t.n - 1] - t.gx[a]); for (float o = t.gx[a]; a < t.n; a++) { t.gx[a] = x + (t.gx[a] - o) * k; t.gw[a] *= k; } t.moved = t.fixed = true; ends(t); }     // 행동이 남은 유닛이 (수) 있습니다: 수가 들어가는 빈칸은 그대로 두고 마지막 낱말만 좁힌다
        else if ((t.id >= 487 && t.id < 936) || (t.id >= 1210 && t.id < 4040)) {                    // 기체 이름, 무기 이름(그림이 앞에 붙은 것은 무기 목록용으로 칸이 조금 더 넓다)
            const float room = t.id < 936 ? 126.f : t.n && (t.c[0] == 0xF3 || t.c[0] == 0xF4) ? 146.f : 128.f; if (t.r > t.x + room) { put_lines(t, (float)t.x, t.x + room); t.moved = true; } }
        else for (const Edge& e : edges) if (e.id == t.id && (!e.y || e.y == t.y)) { put_lines(t, (float)(t.x + e.dx), (float)(t.x + e.dx + e.room)); t.moved = true; break; } }
    // 같은 줄에서 앞 글에 덮인 글은 오른쪽으로 민다. 화면 끝에 닿으면 폭을 줄인다
    for (int i = 0; i < n; i++) { Text& t = *row[i]; if (t.fixed || t.r < t.l) continue; const Text* over = nullptr;
        for (int j = 0; j < n; j++) { const Text& p = *row[j]; if (j == i || !(p.kind & t.kind) || p.fixed || p.r < p.l || abs(p.y - t.y) > 6 || p.l + 4 > t.l || !hit(p, t)) continue; if (!over || p.r > over->r) over = &p; }
        float x = (float)t.x; if (over) x += over->r + 7 - t.l; if (!over && t.r <= 312) continue;
        put_lines(t, x, 310); t.moved = true; }
#ifndef __SWITCH__
    // PC 시험용: 처음 보는 글의 번호와 자리를 적는다
    static const bool tell = getenv("OB_TEXT"); static std::set<uint64_t> seen; if (tell) for (int i = 0; i < n; i++) { const Text& t = *row[i]; if (t.r > t.l && seen.insert((uint64_t)t.id << 32 | (uint32_t)(t.x & 0xFFFF) << 16 | (t.y & 0xFFFF)).second) printf("[글] %d %d %d %.0f %.0f %d\n", t.id, t.x, t.y, t.l, t.r, t.moved); }
#endif
}
extern "C" {
void ob_pfs_is_plug(uint8_t*, recomp_context*); static void ob_none(uint8_t*, recomp_context*) {}
static void sr_layout(uint8_t* rdram, recomp_context*) { if (korean) layout(rdram); }
static const Text* at(uint32_t i, uint32_t p, uint32_t& k) { if (!korean || (i & 0xFF) >= OBJS) return nullptr; i &= 0xFF; k = (p - (OBJ + i * 52 + 12)) / 2; return text[i].live && text[i].moved && k < (uint32_t)text[i].n ? &text[i] : nullptr; }
// 다음에 그릴 글자를 정한다: 게임이 읽은 것 대신 여기서 정리한 글을 준다
static void sr_code(recomp_context* ctx, uint32_t i, uint32_t p) { i &= 0xFF; if (!korean || i >= OBJS || !text[i].live || text[i].raw) return; const uint32_t k = (p - (OBJ + i * 52 + 12)) / 2; ctx->r4 = k < (uint32_t)text[i].n ? text[i].c[k] : 0xFFFF; }
// 긴 문장을 글 칸에 옮길 때 칸을 넘어 다음 글의 번호와 자리를 덮어쓰지 않게 19글자에서 멈춘다 (나머지는 그릴 때 롬에서 읽는다)
static void sr_copy(uint8_t*, recomp_context* ctx) { const uint32_t i = (uint32_t)ctx->r19 & 0xFF, last = OBJ + i * 52 + 12 + (LEN - 1) * 2; if (korean && i < OBJS && (uint32_t)ctx->r6 > last) ctx->r6 = (int32_t)last; }
// 방금 쓴 사각형 명령(E4·E1·F1)의 가로 자리와 배율만 바꾼다
static void rect(uint8_t* rdram, gpr c, uint16_t code, float x, float w) {
    if ((uint32_t)MEM_W(-4, c) != 0xF1000000u || (uint32_t)MEM_W(-20, c) >> 24 != 0xE4) return; const int l = std::max(0, (int)lroundf(x * 4)), r = std::max(l + 4, (int)lroundf((x + w) * 4));
    MEM_W(-20, c) = (int32_t)(((uint32_t)MEM_W(-20, c) & 0xFF000FFF) | (uint32_t)(r & 0xFFF) << 12); MEM_W(-16, c) = (int32_t)(((uint32_t)MEM_W(-16, c) & 0xFF000FFF) | (uint32_t)(l & 0xFFF) << 12);
    MEM_W(0, c) = (int32_t)((uint32_t)lroundf(adv(code) * 4096 / (r - l)) << 16 | 0x400);
}
static void sr_rect(uint8_t* rdram, recomp_context* ctx, uint32_t i, uint32_t p) { uint32_t k; const Text* t = at(i, p, k); if (t && t->c[k]) rect(rdram, ctx->r8, t->c[k], t->gx[k], t->gw[k]); }
// 설명 글(0x800FBAB0에 536바이트짜리 두 개): 정신 설명과 승리·패배 조건은 창(20~300)보다 긴 줄이 있다. 그런 줄만 폭을 줄인다
// 대사(「나 괄호로 시작)는 한 줄이 182점까지 넉넉히 들어간다. 긴 이름이 들어가거나 낱말을 한 줄에 두려고 조금 넘긴 줄은 그 안에 맞춘다
static constexpr float SAY = 182;
static void sr_rect3(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t i = (uint32_t)ctx->r22 & 0xFF; if (!korean || i > 1) return; const gpr o = (int32_t)(0x800FBAB0 + i * 536), p = ctx->r20; const int id = MEM_HU(0, o), c0 = MEM_HU(12, o); const bool say = id > 5640 && (c0 == 0xDC || c0 == 0xE0); if (!say && !((id >= 5150 && id <= 5181) || (id >= 5567 && id <= 5640))) return;
    auto brk = [&](gpr q) { return MEM_HU(0, q) >= 0xFFFD; }; gpr a = p; while (a > o + 12 && !brk(a - 2)) a -= 2; const uint16_t c = MEM_HU(0, p); if (!c || c >= 0xFFFD) return;
    float full = 0, x = 0; for (gpr q = a; q < o + 12 + 500 && !brk(q); q += 2) { if (q < p) x += adv(MEM_HU(0, q)); full += adv(MEM_HU(0, q)); }
    const int x0 = MEM_W(4, o); if (say) { if (full > SAY) rect(rdram, ctx->r8, c, x0 + x * SAY / full, adv(c) * SAY / full); return; }
    if (x0 >= 16 && x0 + full <= 300) return; const float left = (float)std::max(x0, 24), k = std::min(1.f, (297 - left) / full); rect(rdram, ctx->r8, c, left + x * k, adv(c) * k);
}
static void sr_code1(uint8_t*, recomp_context* ctx) { sr_code(ctx, (uint32_t)ctx->r22, (uint32_t)ctx->r20); }
static void sr_rect1(uint8_t* rdram, recomp_context* ctx) { sr_rect(rdram, ctx, (uint32_t)ctx->r22, (uint32_t)ctx->r20); }
static void sr_code2(uint8_t*, recomp_context* ctx) { sr_code(ctx, (uint32_t)ctx->r18, (uint32_t)ctx->r22); }
static void sr_rect2(uint8_t* rdram, recomp_context* ctx) { sr_rect(rdram, ctx, (uint32_t)ctx->r18, (uint32_t)ctx->r22); }
static float unbits(uint32_t v) { float f; memcpy(&f, &v, 4); return f; } static uint32_t bits(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }
// 이름 칸의 커서: 그 칸 글자가 옮겨 간 자리로
static void sr_name_cursor(uint8_t* rdram, recomp_context* ctx) {
    if (!korean || (uint32_t)ctx->r5 != 16) return; layout(rdram); const float x = unbits((uint32_t)ctx->r6), y = unbits((uint32_t)ctx->r7);
    for (const Text& t : text) if (t.live && t.fixed && t.id >= (int)NAME_KANA && t.x == (int)x && t.y == (int)y) { ctx->r6 = (int32_t)bits(t.gx[0]); MEM_W(20, ctx->r29) = (int32_t)bits(t.n && t.c[0] >= HANGUL ? t.gw[0] * 13 / 14 : 8.f); return; }
}
// 글자판의 커서: 한글이 있는 쪽은 칸이 10점이다
static void sr_key_cursor(uint8_t* rdram, recomp_context* ctx) {
    if (!korean || !MEM_W(0, (gpr)(int32_t)0x801C7148)) return; const int i = MEM_H(0, (gpr)(int32_t)0x801C7228), c = (int16_t)ctx->r17; if (i < 0 || i >= 121 || c < 0 || c >= 15) return;
    MEM_W(0, (gpr)(int32_t)0x801005F0) = (int32_t)bits(48.f + c / 5 * 56 + c % 5 * 10); MEM_W(0, (gpr)(int32_t)0x801005FC) = (int32_t)bits(10.f);
}
}
extern const LiveHook live_hooks[] = {{"main", 0x8008DCB4, "sr_layout"}, {"main", 0x8008EBC0, "sr_layout"}, {"main", 0x8008E3B0, "sr_code1"}, {"main", 0x8008E698, "sr_code1"}, {"main", 0x8008EE04, "sr_code2"}, {"main", 0x8008F0EC, "sr_code2"}, {"main", 0x8008D08C, "sr_copy"}, {"main", 0x8008D0BC, "sr_copy"}, {"main", 0x8008E68C, "sr_rect1"}, {"main", 0x8008F0E0, "sr_rect2"}, {"main", 0x8008E234, "sr_rect3"},
    {"ov7", 0x801C2910, "sr_name_cursor"}, {"ov7", 0x801C2DE4, "sr_key_cursor"}};
extern const size_t live_hook_count = sizeof live_hooks / sizeof *live_hooks;
#define F(n) {#n, (void*)n}
extern const ObImport game_imports[] = {F(ob_none), F(ob_pfs_is_plug), F(sr_layout), F(sr_code1), F(sr_code2), F(sr_copy), F(sr_rect1), F(sr_rect2), F(sr_rect3), F(sr_name_cursor), F(sr_key_cursor)};
extern const size_t game_import_count = sizeof game_imports / sizeof *game_imports;
// 이름에 쓰는 히라가나 자리의 글자가 한글로 바뀌어 있으면 한글판이다 (문장 묶음: 롬 0x1A34980, 개수 다음에 {자리, 크기}, 문장마다 8바이트 뒤부터 글자)
void game_rom_ready(std::vector<uint8_t>& rom, bool) {
    const uint32_t B = 0x1A34980; auto w = [&](uint32_t a) { return a + 4 <= rom.size() ? (uint32_t)rom[a] << 24 | rom[a + 1] << 16 | rom[a + 2] << 8 | rom[a + 3] : 0u; }; korean = true;
    for (uint32_t i = 0; i < 0x28; i++) { const uint32_t o = B + w(B + 4 + (NAME_KO + i) * 8) + 8; name_glyph[i] = o + 2 <= rom.size() ? rom[o] << 8 | rom[o + 1] : 0; korean &= name_glyph[i] >= HANGUL && name_glyph[i] < 0xFFFD; }
    confirm_short.clear(); for (uint32_t o = B + w(B + 4 + 5213 * 8) + 8; korean && o + 2 <= rom.size() && confirm_short.size() < LEN; o += 2) { const uint16_t c = rom[o] << 8 | rom[o + 1]; if (c >= 0xFFFD) break; confirm_short.push_back(c); }
    if (korean) printf("[롬] 한글판: 글자 자리를 다시 잡음\n");
}
void game_init(uint8_t*) {}
void game_frame(uint8_t*) {}
bool game_key(int, bool) { return false; }
std::string game_stat() { return ""; }
