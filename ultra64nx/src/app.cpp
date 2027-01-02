// 울트라64NX 화면. 팩이 꽂힌 선반에서 게임을 고르고, 바로 하거나 홈 메뉴에 설치하거나 NSP로 저장한다
#include <algorithm>
#include <cmath>
#include <memory>
#include <thread>
#include "gfx.hpp"
#include "lib.hpp"
#include "plat.hpp"
#include "update.hpp"
namespace {
constexpr uint32_t INK = 0xFFF3EEDF, SUB = 0xFFAFC0B8, DIM = 0xFF7E938B, GOLD = 0xFFF2B552, DARK = 0xFF241A08, BAD = 0xFFFF9D8F, GOOD = 0xFF8FD19E, CARD = 0xFF1F3330, LINE = 0xFF385450;
enum class Page { Shelf, Detail, Pad, Help, Online, Working, Message, Question };
enum RowId { RUN, INSTALL, NSP, PATCH, TITLE, RES, WIDE, FX, WHERE };
struct Row { RowId id; std::string label, value, desc; bool choice; };
struct Card { Rom rom; Image cover; Bytes icon; float lift = 0; int have = 0; std::string have_ver; };
struct Area { float x, y, w, h; int act; };      // act: 1000보다 작으면 단추, 1000+n은 n번째 팩, 2000+n은 n번째 줄
bool plain_jpeg(const Bytes& b) {      // 홈 메뉴가 그대로 받는 그림인가 (256x256, 기본 방식)
    if (b.size() < 20 || b.size() > 0x1E000 || b[0] != 0xFF || b[1] != 0xD8) return false; size_t p = 2; while (p + 9 < b.size() && b[p] == 0xFF) { const int m = b[p + 1]; const size_t n = b[p + 2] << 8 | b[p + 3]; if (m == 0xC0) return (b[p + 5] << 8 | b[p + 6]) == 256 && (b[p + 7] << 8 | b[p + 8]) == 256; if (m > 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) return false; if (m == 0xDA) return false; p += 2 + n; } return false;
}
class App {
public:
    explicit App(Catalog c) : cat(std::move(c)) { back.w = Gfx::W; back.h = Gfx::H; back.px.resize(size_t(Gfx::W) * Gfx::H); g.fonts(plat::fonts()); paint_back(); settings.load(); rescan(); if (settings.flag("net") == "ok") { settings.flag("net", "try"); look(); } }      // 한 번이라도 된 적이 있으면 켤 때 조용히 확인한다. 확인하다 꺼졌으면("try") 다음부터는 직접 누를 때만
    void loop() { Input in; while (!over && plat::poll(in)) { handle(in); if (page == Page::Working) { if (fetching) watch_update(); else watch(); } else if (checker.joinable()) watch_check(); animate(); if (dirty || moving) { draw(); plat::present(g.pixels()); dirty = false; } } if (worker.joinable()) worker.join(); stop_check(); }
private:
    Gfx g; Catalog cat; Settings settings; Found found; std::vector<PatchFile> patches; std::vector<Card> cards; Keys keys; std::string key_note, filter, filter_name; Image back; Page page = Page::Shelf, after = Page::Shelf; int sel = 0, row = 0, top = 0; float scroll = 0; bool dirty = true, moving = false, over = false; std::vector<Area> areas; Setup set; std::vector<Row> rows;
    std::unique_ptr<Update> up; std::thread checker; bool fetching = false; int utop = 0; std::unique_ptr<Job> job; std::thread worker; float shown = 0; std::string step, head, body; bool sad = false, leave = false; std::function<void()> yes; std::string yes_name;
    Card& card() { return cards[sel]; } const Game& game() { return *card().rom.game; }

    void paint_back() {      // 바탕: 짙은 초록빛 방, 왼쪽 위에서 들어오는 옅은 빛
        for (int y = 0; y < Gfx::H; y++) for (int x = 0; x < Gfx::W; x++) { const float d = std::hypot((x - 260) / 900.f, (y + 60) / 620.f), k = std::clamp(1 - d, 0.f, 1.f); const float n = ((x * 7 + y * 13) % 8) / 8.f; auto c = [&](float a, float b) { return uint32_t(a + (b - a) * k * k + n); }; back.px[y * Gfx::W + x] = 0xFF000000u | c(30, 62) << 16 | c(32, 70) << 8 | c(18, 38); }
    }
    Image label(const Game& gm) {      // 표지가 없을 때: 게임 이름을 적은 딱지
        Image im; im.w = im.h = 256; im.px.resize(256 * 256); uint32_t k = 7; for (unsigned char c : gm.id) k = k * 31 + c; static const uint32_t A[6][3] = {{0xFF8E3B2E, 0xFF5A211B, 0xFFF0C987}, {0xFF2F5D8A, 0xFF1B3553, 0xFFF3D27A}, {0xFF3E7A52, 0xFF21452E, 0xFFF4E3B0}, {0xFF7A4B8C, 0xFF432A4F, 0xFFF2C9D8}, {0xFF9A6A1F, 0xFF573A10, 0xFFFCE9BE}, {0xFF2C7C80, 0xFF164548, 0xFFF2E6C4}}; const auto& c = A[k % 6];
        g.to(&im); g.round(0, 0, 256, 256, 0, c[0], c[1]); for (int i = 0; i < 4; i++) g.rect(0, 22 + i * 10, 256, 4, (c[2] & 0xFFFFFF) | (0xB0 - i * 0x28) << 24); int size = 44; std::vector<std::string> l; for (; size > 18; size -= 2) { l = g.wrap(size, gm.title, 224, true); bool ok = l.size() <= 3 && !(l.size() > 1 && size > 30 && g.width(size, l.back(), true) < size * 2); for (size_t p = 0, q; p < gm.title.size(); p = q + 1) { q = std::min(gm.title.find(' ', p), gm.title.size()); if (g.width(size, gm.title.substr(p, q - p), true) > 224) ok = false; } if (ok) break; }
        float y = 158 - (l.size() - 1) * size * .62f + size * .36f; for (auto& s : l) { g.text(128, y, size, c[2], s, Gfx::C, true); y += size * 1.24f; } g.screen(); return im;
    }
    void cover(Card& c) {
        const Game& gm = *c.rom.game; const std::string dir = plat::root() + "/covers/", stem = c.rom.file.substr(0, c.rom.file.rfind('.')); Bytes b;
        for (auto& n : {stem, gm.id, gm.engine}) { for (const char* x : {".jpg", ".png", ".jpeg"}) if (try_read(dir + n + x, b)) break; if (!b.empty()) break; } if (b.empty() && !gm.cover.empty()) try_read(plat::data() + "/" + gm.cover, b);
        Image im; if (!b.empty()) im = decode_image(b); if (im.w) { c.cover = square(im, 256); c.icon = plain_jpeg(b) ? b : encode_jpeg(c.cover, 92); } else { c.cover = label(gm); c.icon = encode_jpeg(c.cover, 92); }
    }
    void rescan() {
        const std::string was = cards.empty() ? "" : card().rom.path; found = scan_roms(cat); patches = list_patches(); filter = load_filter(cat, filter_name); keys = load_keys(key_note); cards.clear(); sel = 0;
        for (auto& r : found.roms) { Card c; c.rom = r; cover(c); c.have = plat::installed(r.game->tid, c.have_ver); if (r.path == was) sel = int(cards.size()); cards.push_back(std::move(c)); } scroll = want_scroll(); dirty = true;
    }
    float want_scroll() const { const int n = int(cards.size()); return n <= 5 ? (n - 1) / 2.f : std::clamp(float(sel), 2.f, n - 3.f); }
    void animate() { moving = false; auto go = [&](float& v, float t) { if (std::fabs(t - v) < .004f) { if (v != t) moving = true; v = t; } else { v += (t - v) * .25f; moving = true; } }; go(scroll, want_scroll()); for (size_t i = 0; i < cards.size(); i++) go(cards[i].lift, int(i) == sel ? 1 : 0); }

    // ---- 고른 게임의 줄들 ----
    std::vector<std::string> patch_choices() { const Game& gm = game(); std::vector<std::string> v; Setup s; s.patch = "auto"; if (!gm.patch.files.empty() || chosen_patch(gm, s, patches)) v.push_back("auto"); for (auto& p : patches) v.push_back(p.name); v.push_back("none"); return v; }
    std::string patch_text() { const Game& gm = game(); if (const PatchFile* p = chosen_patch(gm, set, patches)) return p->name; if (set.patch == "none" || gm.patch.files.empty()) return card().rom.korean ? "이미 한글 패치된 롬" : "없음"; return card().rom.korean && gm.patch.files.size() == 1 ? "이미 한글 패치된 롬" : gm.patch.name; }
    bool fx_on() { return set.fx.empty() ? cat.personal : set.fx == "1"; }
    void build() {
        const Card& c = card(); const Game& gm = game(); rows.clear(); auto add = [&](RowId i, const char* l, const std::string& v, const std::string& d, bool ch) { rows.push_back({i, l, v, d, ch}); };
        add(RUN, "바로 하기", "", "설치하지 않고 시작합니다. 세이브는 SD카드에 남습니다.", false);
        add(INSTALL, "홈 메뉴에 설치", c.have != 1 ? "" : c.have_ver.empty() || !newer(gm.version, c.have_ver) ? "설치됨 " + c.have_ver : "설치됨 " + c.have_ver + " · 새 엔진 " + gm.version, c.have == 1 ? "새로 설치해도 세이브는 지워지지 않습니다." : "홈 메뉴에 게임 아이콘이 생깁니다.", false);
        add(NSP, "NSP 파일로 저장", "", "switch/Ultra64NX/nsp 폴더에 저장합니다.", false);
        add(PATCH, "한글 패치", patch_text(), "patches 폴더에 넣은 파일을 고를 수 있습니다.", patch_choices().size() > 1); add(TITLE, "게임 이름", set.title, "홈 메뉴에 보일 이름입니다.", false);
        if (gm.options) { add(RES, "화면 선명도", set.res == "480" ? "가볍게 640×480" : "높음 960×720", "게임이 느리면 가볍게로 바꿔 보세요.", true); add(WIDE, "처음 화면", set.wide == "1" ? "꽉 찬 화면" : "원래 비율 4:3", "게임 중에는 − 버튼으로 바꿉니다.", true); }
        add(FX, "화면 필터", filter.empty() ? (filter_name.empty() ? "없음" : filter_name) : !gm.options ? filter_name : fx_on() ? "처음부터 켬" : "꺼 둠", filter.empty() ? "filter 폴더에 .glsl 파일을 넣으면 쓸 수 있습니다." : "게임 중에는 오른쪽 스틱을 눌러 바꿉니다.", !filter.empty() && gm.options);
        add(WHERE, "설치할 곳", set.where == "nand" ? "본체" : "SD카드", "게임을 설치할 저장 공간입니다.", true); row = std::min(row, int(rows.size()) - 1);
    }
    void open() { if (cards.empty()) return; set = settings.get(game()); row = 0; page = Page::Detail; build(); dirty = true; }
    void change(int d) {
        Row& r = rows[row]; if (!r.choice) return;
        switch (r.id) {
            case PATCH: { auto v = patch_choices(); size_t i = std::find(v.begin(), v.end(), set.patch) - v.begin(); if (i >= v.size()) i = v[0] == "auto" ? 0 : v.size() - 1; set.patch = v[(i + v.size() + d) % v.size()]; break; }
            case RES: set.res = set.res == "480" ? "720" : "480"; break; case WIDE: set.wide = set.wide == "1" ? "0" : "1"; break; case FX: set.fx = fx_on() ? "0" : "1"; break; case WHERE: set.where = set.where == "nand" ? "sd" : "nand"; break; default: return; }
        settings.set(game(), set); build(); dirty = true;
    }
    void act() {
        switch (rows[row].id) {
            case RUN: start(Work::Run); break; case NSP: start(Work::Nsp); break; case TITLE: if (plat::keyboard("게임 이름", set.title)) { while (!set.title.empty() && set.title.back() == ' ') set.title.pop_back(); if (set.title.empty()) set.title = game().title; settings.set(game(), set); build(); } dirty = true; break;
            case INSTALL: if (card().have == 1) ask("이미 설치돼 있습니다", "지우고 새로 설치할까요?\n세이브는 지워지지 않습니다.", "설치", [this] { start(Work::Install); }); else start(Work::Install); break; default: change(1); }
    }
    // ---- 온라인 업데이트 ----
    void look() { stop_check(); up.reset(new Update); utop = 0; checker = std::thread([u = up.get(), c = &cat] { u->check(*c); }); dirty = true; }
    void settle() { if (settings.flag("net") == "try" || (up->done && up->error.empty())) settings.flag("net", "ok"); }
    void stop_check() { if (!checker.joinable()) return; up->stop = true; checker.join(); settle(); if (!up->done || !up->error.empty()) up.reset(); }
    void watch_check() { if (!up->done) return; checker.join(); dirty = true; settle(); if (!up->error.empty() && page != Page::Online) up.reset(); }
    bool ready() const { return up && !checker.joinable() && up->error.empty(); }       // 확인이 끝난 목록이 있다
    void fetch() { up->done = false; up->stop = false; fetching = true; shown = 0; step = ""; page = Page::Working; dirty = true; plat::busy(true); worker = std::thread([u = up.get()] { u->apply(); }); }
    void watch_update() {
        slide(up->progress, up->step()); if (!up->done) return; worker.join(); plat::busy(false); fetching = false; dirty = true; const std::string err = up->error; const int a = up->added, r = up->renewed; const bool again = up->restart; up.reset(); std::string t = a ? "게임 " + std::to_string(a) + "개가 추가됐습니다.\n본인 롬을 roms 폴더에 넣으면 목록에 나옵니다." : ""; if (r) t += (t.empty() ? "" : "\n\n") + ("새 엔진 " + std::to_string(r) + "개를 받았습니다.\n홈 메뉴에 설치한 게임은 다시 설치해야 바뀝니다.");
        if (again) { if (!err.empty()) t += (t.empty() ? "" : "\n\n") + err; tell(err.empty() ? "업데이트했습니다" : "앱은 바꾸지 못했습니다", (t.empty() ? "" : t + "\n\n") + "울트라64NX를 다시 시작합니다.", !err.empty(), Page::Shelf); leave = true; return; }
        cat = load_catalog(); rescan(); if (!err.empty()) tell("다 받지 못했습니다", (t.empty() ? "" : t + "\n\n") + err, true, Page::Shelf); else tell("업데이트했습니다", t, false, Page::Shelf);
    }
    void slide(float p, const std::string& s) { if (s != step || std::fabs(p - shown) > .002f) { step = s; shown += (p - shown) * .35f; dirty = true; } }
    // ---- 작업 ----
    void start(Work w, int allow = 0) { stop_check(); job.reset(new Job); job->work = w; job->cat = &cat; job->rom = card().rom; job->set = set; job->patches = patches; job->icon = card().icon; job->allow = allow; shown = 0; step = ""; page = Page::Working; dirty = true; plat::busy(true); worker = std::thread([j = job.get()] { j->run(); }); }
    void watch() {
        slide(job->progress, job->step()); if (!job->done) return; worker.join(); plat::busy(false); dirty = true; const Work w = job->work;
        if (job->asked) { const int al = job->allow | job->ask.which; ask("확인이 필요합니다", job->ask.text, "계속", [this, w, al] { start(w, al); }); return; } if (!job->error.empty()) { tell("하지 못했습니다", job->error, true, Page::Detail); return; }
        if (w == Work::Run) { if (plat::launch(job->out, job->note)) over = true; else tell("하지 못했습니다", "이 홈브루 메뉴에서는 게임을 이어서 켤 수 없습니다.", true, Page::Detail); return; }
        if (w == Work::Install) { for (auto& c : cards) c.have = plat::installed(c.rom.game->tid, c.have_ver); build(); tell("설치했습니다", "홈 메뉴에서 게임을 시작하세요." + (job->note.empty() ? "" : "\n" + job->note), false, Page::Detail); return; } tell("저장했습니다", job->out.substr(job->out.rfind('/') + 1) + "\n\nSD카드의 switch/Ultra64NX/nsp 폴더에 있습니다." + (job->note.empty() ? "" : "\n" + job->note), false, Page::Detail);
    }
    void tell(const std::string& h, const std::string& b, bool bad, Page to) { head = h; body = b; sad = bad; after = to; page = Page::Message; dirty = true; }
    void ask(const std::string& h, const std::string& b, const std::string& y, std::function<void()> f) { head = h; body = b; sad = false; yes = std::move(f); yes_name = y; page = Page::Question; dirty = true; }

    // ---- 조작 ----
    void handle(const Input& in) {
        uint32_t k = in.down; if (in.tap) for (auto i = areas.rbegin(); i != areas.rend(); ++i) if (in.x >= i->x && in.x < i->x + i->w && in.y >= i->y && in.y < i->y + i->h) { if (i->act < 1000) k |= i->act; else if (i->act < 2000) { const int n = i->act - 1000; if (n == sel) k |= A; else sel = n, dirty = true; } else { const int n = i->act - 2000; if (n == row) k |= A; else row = n, dirty = true; } break; }
        if (!k) return; dirty = true;
        switch (page) {
            case Page::Shelf: if (k & PLUS) over = true; else if (k & X) rescan(); else if (k & Y) { page = Page::Help; after = Page::Shelf; } else if (k & MINUS) { page = Page::Online; if (!ready() && !checker.joinable()) look(); } else if (!cards.empty()) { const int n = int(cards.size()); if (k & LEFT) sel = (sel + n - 1) % n; if (k & RIGHT) sel = (sel + 1) % n; if (k & A) open(); } break;
            case Page::Detail: { const int n = int(rows.size()); if (k & B) page = Page::Shelf; else if (k & X) page = Page::Pad; else if (k & UP) row = (row + n - 1) % n; else if (k & DOWN) row = (row + 1) % n; else if (k & LEFT) change(-1); else if (k & RIGHT) change(1); else if (k & A) act(); break; }
            case Page::Pad: if (k & (A | B | X)) page = Page::Detail; break; case Page::Help: if (k & (A | B | Y)) page = Page::Shelf; break; case Page::Message: if (!(k & (A | B))) break; if (leave) { plat::launch(plat::self(), ""); over = true; } else page = after; break;
            case Page::Online: if (k & B) { if (!ready() && !checker.joinable()) up.reset(); page = Page::Shelf; } else if (ready()) { const int n = int(up->list.size()); if (k & DOWN) utop = std::min(utop + 1, std::max(0, n - 9)); if (k & UP) utop = std::max(0, utop - 1); if ((k & A) && up->count()) fetch(); } else if ((k & A) && !checker.joinable()) look(); break;
            case Page::Question: if (k & A) { auto f = yes; f(); } else if (k & B) page = Page::Detail; break; case Page::Working: break; }
    }
    // ---- 그리기 ----
    void cart(float cx, float bottom, float w, const Image& im, float on) {        // 팩 하나. 높이는 폭의 1.2배
        const float h = w * 1.2f, x = cx - w / 2, y = bottom - h, r = w * .11f, in = w * .07f, lw = w - in * 2, light = .62f + .38f * on; g.shadow(x + 2, y + 8, w - 4, h, r, 10 + 10 * on, 0x90000000);
        auto tone = [&](uint32_t c) { uint32_t o = c & 0xFF000000; for (int s = 0; s < 24; s += 8) o |= uint32_t((c >> s & 255) * light) << s; return o; }; if (on > .5f) g.round(x - 5, y - 5, w + 10, h + 10, r + 5, (GOLD & 0xFFFFFF) | uint32_t((on - .5f) * 2 * 255) << 24);
        g.round(x, y, w, h, r, tone(0xFF7B858A), tone(0xFF4A5459)); g.round(x + 2, y + 2, w - 4, h * .4f, r - 2, 0x18FFFFFF, 0x00FFFFFF); g.round(x + in - 3, y + in - 3, lw + 6, lw + 6, w * .045f, tone(0xFF2B3337)); g.image(im, x + in, y + in, lw, lw, w * .035f, light);
        for (int i = 0; i < 7; i++) g.round(x + w * (.2f + i * .086f), y + h - w * .15f, w * .045f, w * .15f, 2, tone(0xFF39434A), tone(0xFF2D363B));
    }
    void hint(float& x, const char* name, const std::string& what, uint32_t act, bool main = false) {        // 오른쪽부터 왼쪽으로 놓는다
        const int tw = g.width(22, what); const float r = 17, w = r * 2 + 10 + tw; x -= w; g.round(x, 690 - r, r * 2, r * 2, r, main ? GOLD : 0xFF4B6660); g.text(x + r, 698, 22, main ? DARK : INK, name, Gfx::C, true); g.text(x + r * 2 + 10, 698, 22, INK, what); areas.push_back({x - 12, 655, w + 24, 65, int(act)}); x -= 36;
    }
    void foot(std::initializer_list<std::tuple<const char*, const char*, uint32_t>> l) { g.rect(48, 656, 1184, 1, LINE); float x = 1232; bool first = true; for (auto& [n, w, a] : l) { hint(x, n, w, a, first); first = false; } }
    void brand(float x, float y, int size) { const int w = g.text(x, y, size, INK, "Ultra64", Gfx::L, true); g.text(x + w + 2, y, size, GOLD, "NX", Gfx::L, true); }
    void draw() {
        areas.clear(); g.clear(back); switch (page) { case Page::Shelf: shelf(); break; case Page::Detail: detail(); break; case Page::Pad: pad(); break; case Page::Help: help(); break; case Page::Online: online(); break; case Page::Working: working(); break; default: dialog(); }
    }
    void header() {
        brand(56, 66, 38); g.text(1224, 62, 20, DIM, std::string(APP_VERSION) + (cat.personal ? " 개인용" : ""), Gfx::R);
    }
    void shelf() {
        header(); if (cards.empty()) { empty(); return; } const int n = int(cards.size());
        for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) { if ((i == sel) != (pass == 1)) continue; const Card& c = cards[i]; const float cx = 640 + (i - scroll) * 230, w = 196 + 48 * c.lift; if (cx < -150 || cx > 1430) continue; cart(cx, 488 - 38 * c.lift, w, c.cover, c.lift); areas.push_back({cx - w / 2, 130, w, 360, 1000 + i}); }
        g.shadow(0, 470, 1280, 30, 0, 10, 0x70000000); g.round(-10, 470, 1300, 34, 0, 0xFF2C4742, 0xFF1A2C29); g.rect(0, 470, 1280, 2, 0xFF5B7E76);       // 팩이 꽂힌 선반
        const Card& c = card(); const Game& gm = game(); const Setup s = settings.get(gm); set = s; g.text(640, 566, 36, INK, s.title, Gfx::C, true, 1100); const std::string p = patch_text(); std::string info = (c.rom.where.empty() ? "" : c.rom.where + " · ") + mb(c.rom.size) + (c.rom.inner.empty() ? "" : " · zip"); if (p != "없음") info += " · 한글"; if (c.have == 1) info += " · 설치됨"; g.text(640, 604, 22, SUB, info, Gfx::C);
        if (n > 5) g.text(56, 690 + 8, 20, DIM, std::to_string(sel + 1) + " / " + std::to_string(n)); else if (found.unknown) g.text(56, 698, 18, DIM, "지원하지 않는 롬 " + std::to_string(found.unknown) + "개는 숨겼습니다"); foot({{"A", "고르기", A}, {"X", "다시 찾기", X}, {"Y", "도움말", Y}, {"−", "업데이트", MINUS}, {"+", "끝내기", PLUS}}); news();
    }
    void news() {       // 새로 받을 것이 있으면 위에 알린다
        if (!ready() || !up->count()) return; int fresh = 0; for (auto& c : up->list) if (c.kind == Change::New) fresh++; const std::string t = fresh ? "새 게임 " + std::to_string(fresh) + "개 · − 버튼" : "업데이트 있음 · − 버튼"; const int w = g.width(20, t, true) + 36; g.round(640 - w / 2.f, 36, w, 40, 20, GOLD); g.text(640, 63, 20, DARK, t, Gfx::C, true); areas.push_back({640 - w / 2.f, 30, float(w), 52, MINUS});
    }
    void online() {
        g.text(56, 74, 34, INK, "업데이트", Gfx::L, true); if (checker.joinable()) { g.text(56, 150, 24, SUB, "확인하는 중…"); foot({{"B", "뒤로", B}}); return; } if (!ready()) { float y = 150; for (auto& s : g.wrap(24, up ? up->error : "", 1100)) { g.text(56, y, 24, BAD, s); y += 38; } foot({{"A", "다시 하기", A}, {"B", "뒤로", B}}); return; }
        float y = 100; const int n = int(up->list.size()); for (int i = utop; i < std::min(n, utop + 9); i++) { const Change& c = up->list[i]; const bool on = c.kind != Change::Same; if (i) g.rect(56, y, 1168, 1, LINE); g.text(64, y + 37, 24, on ? INK : SUB, c.title, Gfx::L, on, 640); const std::string size = c.size ? " · " + mb(c.size) : "";
            g.text(1216, y + 37, 22, on && c.kind != Change::NeedApp ? GOLD : DIM, c.kind == Change::New ? "새 게임" + size : c.kind == Change::NeedApp ? "앱을 먼저 업데이트하세요" : on ? c.from + " → " + c.to + size : "최신 " + (c.from.empty() ? c.to : c.from), Gfx::R); y += 54; }
        const int k = up->count(); g.text(56, 632, 20, SUB, k ? "게임 롬은 받지 않습니다. 본인 롬을 roms 폴더에 넣으세요." : "모두 최신입니다."); if (n > 9) g.text(1224, 74, 20, DIM, std::to_string(utop + 1) + "–" + std::to_string(std::min(n, utop + 9)) + " / " + std::to_string(n), Gfx::R); if (k) foot({{"A", "모두 받기", A}, {"B", "뒤로", B}}); else foot({{"B", "뒤로", B}});
    }
    void steps(float x, float y, int w, const std::vector<std::pair<std::string, std::string>>& l) { for (auto& [a, b] : l) { g.text(x, y, 24, GOLD, a, Gfx::L, true); for (auto& t : g.wrap(22, b, w)) { y += 32; g.text(x, y, 22, INK, t); } y += 48; } }
    void empty() {
        g.text(56, 190, 40, INK, found.unknown ? "쓸 수 있는 롬이 없습니다" : "롬이 없습니다", Gfx::L, true); g.text(56, 232, 22, SUB, found.unknown ? "찾은 롬 " + std::to_string(found.unknown) + "개는 지원하지 않는 게임이거나 다른 판입니다." : "롬을 넣고 X 버튼을 누르세요.");
        std::string names; for (auto& x : cat.games) names += (names.empty() ? "" : ", ") + x.title; steps(56, 310, 1100, {{"넣을 곳", "SD카드의 switch/Ultra64NX/roms 폴더. zip은 풀지 않아도 됩니다."}, {"지원하는 게임", names + " — 모두 일본판 롬. 한글 패치한 롬도 됩니다."}}); foot({{"X", "다시 찾기", X}, {"Y", "도움말", Y}, {"−", "업데이트", MINUS}, {"+", "끝내기", PLUS}}); news();
    }
    void detail() {
        const Card& c = card(); cart(214, 470, 300, c.cover, 1); float y = 520; for (auto& t : g.wrap(18, c.rom.file, 316)) { if (y > 590) break; g.text(214, y, 18, DIM, t, Gfx::C); y += 26; } g.text(214, y + 4, 20, SUB, (c.rom.where.empty() ? "" : c.rom.where + " · ") + mb(c.rom.size), Gfx::C);
        g.text(444, 74, 34, INK, set.title, Gfx::L, true, 780); float ry = 100; const bool lock = !keys.ok;
        for (size_t i = 0; i < rows.size(); i++) { const Row& r = rows[i]; const bool on = int(i) == row, big = r.id <= NSP; const float h = big ? 56 : 46; if (r.id == PATCH) ry += 12; g.round(420, ry, 812, h - 4, 12, on ? GOLD : big ? CARD : 0x00000000); areas.push_back({420, ry, 812, h - 4, 2000 + int(i)}); const uint32_t ink = on ? DARK : INK, sub = on ? 0xFF5A430F : SUB; const float base = ry + (h - 4) / 2 + 8;
            const int lw = g.text(444, base, big ? 26 : 23, ink, r.label, Gfx::L, big); std::string v = r.value; if ((r.id == INSTALL || r.id == NSP) && lock) v = "prod.keys 필요"; float right = 1208; if (r.choice) { const float my = ry + (h - 4) / 2; arrow(right - 2, my, 1, sub); right -= 24; }
            const int vw = g.text(right, base, 22, r.choice && !on ? INK : sub, v, Gfx::R, false, int(right - 444 - lw - 60)); if (r.choice) arrow(right - vw - 22, ry + (h - 4) / 2, -1, sub); ry += h; }
        g.text(444, 632, 20, SUB, lock && (rows[row].id == INSTALL || rows[row].id == NSP) ? key_note + ". Lockpick_RCM으로 뽑아 switch 폴더에 두세요." : rows[row].desc, Gfx::L, false, 788); foot({{"A", rows[row].id == RUN ? "시작" : rows[row].id == INSTALL ? "설치" : rows[row].id == NSP ? "저장" : "바꾸기", A}, {"X", "조작 보기", X}, {"B", "뒤로", B}});
    }
    void arrow(float x, float y, int d, uint32_t c) { for (int i = 0; i < 8; i++) g.rect(d > 0 ? x - 8 + i : x + 8 - i, y - 8 + i, 1.5f, 16 - i * 2, c); }
    void pad() {
        const Game& gm = game(); g.text(56, 74, 34, INK, gm.title + " 조작", Gfx::L, true, 1100); auto l = gm.pad; l.push_back({"− 버튼", "원래 비율과 꽉 찬 화면 바꾸기"}); l.push_back({"오른쪽 스틱 누르기", "화면 효과 켜고 끄기"}); float y = 112; for (auto& [a, b] : l) { const auto t = g.wrap(22, b, 720); const float h = 22 + t.size() * 30; g.round(48, y, 1184, h, 12, CARD); g.text(72, y + 38, 22, GOLD, a, Gfx::L, true, 380); float ty = y + 38; for (auto& s : t) { g.text(470, ty, 22, INK, s); ty += 30; } y += h + 8; }
        if (!gm.tip.empty()) for (auto& s : g.wrap(20, gm.tip, 1160)) { y += 28; g.text(56, y, 20, SUB, s); } foot({{"B", "뒤로", B}});
    }
    void help() {
        g.text(56, 74, 34, INK, "도움말", Gfx::L, true); steps(56, 132, 560, {{"롬", "switch/Ultra64NX/roms 폴더에 넣습니다. zip도 됩니다."}, {"한글 패치", "patches 폴더에 xdelta, bps, ips 파일을 넣고 게임 화면에서 고릅니다."}, {"표지", "covers 폴더에 롬과 같은 이름의 jpg나 png를 넣습니다."}, {"설치와 NSP 저장", "내 스위치의 prod.keys와 사인패치가 필요합니다. 바로 하기에는 필요 없습니다."}, {"업데이트", "− 버튼을 누르면 새로 지원하는 게임과 고친 엔진을 인터넷으로 받습니다."}});
        const float x = 690; g.round(x - 26, 100, 568, cat.personal ? 430 : 360, 16, CARD); float y = 146; auto para = [&](const std::string& s, uint32_t c, int size) { for (auto& t : g.wrap(size, s, 516)) { g.text(x, y, size, c, t); y += size * 1.5f; } y += 14; };
        para("에뮬레이터가 아닙니다. 켤 때 롬의 게임 코드를 스위치용 기계어로 바꿔 직접 실행합니다.", INK, 22); para("게임과 스위치 키는 들어 있지 않습니다. 본인 게임에서 뽑은 롬만 쓰고, 만든 NSP는 나눠 주지 마세요.", INK, 22); if (cat.personal) para("개인용: 직접 고른 한글 패치와 표지, 필터가 들어 있습니다. 다른 사람에게 주지 마세요.", GOLD, 20); para("제작: 디시인사이드 스위치CFW 갤러리 -루카-", SUB, 18); para("엔진: N64ModernRuntime, N64Recomp, GLideN64 (GPL-3.0). 소스: " + cat.source, SUB, 18); foot({{"B", "뒤로", B}});
    }
    void working() {
        if (fetching) brand(640 - (g.width(64, "Ultra64", true) + g.width(64, "NX", true)) / 2.f, 380, 64); else cart(640, 440, 250, card().cover, 1); g.text(640, 520, 28, INK, step.empty() ? "준비하는 중" : step, Gfx::C, true); g.round(340, 548, 600, 12, 6, 0xFF17251F); g.round(340, 548, std::max(12.f, 600 * std::clamp(shown, 0.f, 1.f)), 12, 6, GOLD); g.text(640, 604, 20, SUB, !fetching && job && job->work == Work::Run ? "잠시만 기다려 주세요." : "끝날 때까지 끄지 마세요.", Gfx::C);
    }
    void dialog() {
        const bool q = page == Page::Question; std::vector<std::string> l; for (auto& s : g.wrap(23, body, 760)) l.push_back(s); const float h = 146 + l.size() * 34, y0 = std::max(60.f, 320 - h / 2); g.shadow(200, y0, 880, h, 20, 24, 0x80000000); g.round(200, y0, 880, h, 20, CARD); g.round(240, y0 + 46, 14, 14, 7, sad ? BAD : q ? GOLD : GOOD); g.text(268, y0 + 64, 30, INK, head, Gfx::L, true, 760); float y = y0 + 122; for (auto& s : l) { g.text(240, y, 23, SUB, s); y += 34; }
        if (q) foot({{"A", yes_name.c_str(), A}, {"B", "취소", B}}); else foot({{"A", "확인", A}});
    }
};
}
void app_run() { App(load_catalog()).loop(); }
