#include <algorithm>
#include <cstdio>
#include <sys/stat.h>
#include "net.hpp"
#include "nso.hpp"
#include "plat.hpp"
#include "update.hpp"
std::string Update::step() { std::lock_guard l(m); return now_; }
void Update::say(const std::string& s, float p) { { std::lock_guard l(m); now_ = s; } progress = p; }
int Update::count() const { int n = 0; for (auto& c : list) if (c.kind != Change::Same && c.kind != Change::NeedApp) n++; return n; }
uint64_t Update::bytes() const { uint64_t n = 0; for (auto& c : list) if (c.kind != Change::NeedApp) n += c.size; return n; }
void Update::check(const Catalog& cur) {
    try {
        plat::Online net; say("업데이트를 확인하는 중", 0); feed = parse_catalog(http_get(plat::feed() + "index.txt", 0x40000, stop)); if (feed.app.empty()) throw Fail("업데이트 목록을 읽지 못했습니다."); if (feed.format != 1) throw Fail("이 버전으로는 더 이상 업데이트할 수 없습니다.\n새 울트라64NX를 받아서 덮어써 주세요.");
        const bool app = newer(feed.app, APP_VERSION) && !feed.base.name.empty(); list.push_back({app ? Change::App : Change::Same, "울트라64NX", APP_VERSION, feed.app, app ? feed.base.size : 0u});
        for (const Game& g : feed.games) { const Game* o = cur.find(g.id); const bool need = newer(g.needs, APP_VERSION), fresh = !o || newer(g.version, o->version); const uint64_t n = fresh ? uint64_t(g.main.size) + g.npdm.size : 0; if (fresh && (g.main.name.empty() || g.npdm.name.empty())) continue; list.push_back({!fresh ? Change::Same : need ? Change::NeedApp : o ? Change::Engine : Change::New, g.title, o ? o->version : "", g.version, n, &g}); }
    } catch (const std::bad_alloc&) { error = "메모리가 부족합니다."; } catch (const std::exception& e) { error = e.what(); } done = true;
}
Bytes Update::take(const Item& i, float a, float b) {
    Bytes d = http_get(plat::feed() + "f/" + i.name, size_t(i.size) + 1, stop, [&](float p) { progress = a + (b - a) * p; }); if (d.size() != i.size || sha_hex(d) != i.sha) throw Fail("받은 파일이 올바르지 않습니다.\n잠시 뒤에 다시 해 주세요."); return d;      // 목록에 적힌 확인값과 다르면 쓰지 않는다
}
void Update::apply() {
    try {
        plat::Online net; const float total = float(std::max<uint64_t>(bytes(), 1)); float at = 0; mkdir(games_dir().c_str(), 0777); const int64_t room = plat::free_space(false); if (room >= 0 && uint64_t(room) < bytes() * 2 + 0x4000000) throw Fail("SD카드에 빈 공간이 모자랍니다.");
        for (auto& c : list) { if (c.kind != Change::New && c.kind != Change::Engine) continue; const Game& g = *c.game; say(c.title + (c.kind == Change::New ? " 받는 중" : " 새 엔진 받는 중"), at / total);
            const Bytes a = take(g.main, at / total, (at + g.main.size) / total), b = take(g.npdm, (at + g.main.size) / total, (at + c.size) / total), t(g.raw.begin(), g.raw.end()); at += c.size; const std::string txt = games_dir() + "/" + g.id + ".txt"; Bytes old; std::vector<std::string> gone; if (try_read(txt, old)) try { for (auto& o : parse_catalog(old).games) for (auto* i : {&o.main, &o.npdm}) if (!i->name.empty() && i->name != g.main.name && i->name != g.npdm.name) gone.push_back(i->name); } catch (const Fail&) {}
            write_file(games_dir() + "/" + g.main.name, {&a}); write_file(games_dir() + "/" + g.npdm.name, {&b}); write_file(txt, {&t}); for (auto& n : gone) remove((games_dir() + "/" + n).c_str()); (c.kind == Change::New ? added : renewed)++; }       // 목록은 마지막에 바꾼다. 중간에 끊겨도 전의 것이 그대로 남는다
        for (auto& c : list) if (c.kind == Change::App) { say("울트라64NX 받는 중", at / total); const Bytes base = take(feed.base, at / total, (at + c.size) / total); say("울트라64NX를 바꾸는 중", 1); const std::string self = plat::self(); const Bytes next = nro_new_code(base, read_file(self)); restart = true; plat::drop_data(); write_file(self + ".new", {&next}); remove((self + ".bak").c_str());
            if (rename(self.c_str(), (self + ".bak").c_str())) { remove((self + ".new").c_str()); throw Fail("앱 파일을 바꾸지 못했습니다."); } if (rename((self + ".new").c_str(), self.c_str())) { rename((self + ".bak").c_str(), self.c_str()); throw Fail("앱 파일을 바꾸지 못했습니다."); } remove((self + ".bak").c_str()); }
        progress = 1;
    } catch (const std::bad_alloc&) { error = "메모리가 부족합니다."; } catch (const std::exception& e) { error = e.what(); } done = true;
}
