#include <algorithm>
#include <cstdio>
#include <dirent.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>
#include "lib.hpp"
#include "nso.hpp"
#include "patch.hpp"
#include "plat.hpp"
// ---- 파일 ----
bool is_file(const std::string& p, uint64_t* size) { struct stat s; if (stat(p.c_str(), &s) || !S_ISREG(s.st_mode)) return false; if (size) *size = s.st_size; return true; }
struct Closer { void operator()(FILE* f) const { fclose(f); } }; using Handle_ = std::unique_ptr<FILE, Closer>;
bool try_read(const std::string& p, Bytes& o) {
    Handle_ f(fopen(p.c_str(), "rb")); if (!f || fseek(f.get(), 0, SEEK_END)) return false; const long n = ftell(f.get()); if (n < 0 || n > 0x10000000) return false; rewind(f.get()); o.resize(n); size_t at = 0;
    while (at < o.size()) { const size_t r = fread(&o[at], 1, std::min<size_t>(o.size() - at, 0x400000), f.get()); if (!r) return false; at += r; } return true;
}
Bytes read_file(const std::string& p) { Bytes b; if (!try_read(p, b)) throw Fail("파일을 읽지 못했습니다\n" + p); return b; }
void write_file(const std::string& p, std::initializer_list<const Bytes*> parts, const Progress& pr) {       // 다 쓴 뒤에 이름을 바꿔서, 중간에 꺼져도 반쪽 파일이 남지 않는다
    const std::string t = p + ".tmp"; size_t total = 0, done = 0; for (auto* b : parts) total += b->size(); remove(t.c_str()); Handle_ f(fopen(t.c_str(), "wb")); if (!f) throw Fail("파일을 만들지 못했습니다\n" + p); bool ok = true;
    for (auto* b : parts) for (size_t at = 0; ok && at < b->size();) { const size_t n = std::min<size_t>(b->size() - at, 0x400000); ok = fwrite(b->data() + at, 1, n, f.get()) == n; at += n; done += n; if (pr) pr(float(done) / total); }
    if (fclose(f.release())) ok = false; if (ok) { remove(p.c_str()); ok = !rename(t.c_str(), p.c_str()); } if (!ok) { remove(t.c_str()); throw Fail("SD카드에 쓰지 못했습니다. 빈 공간을 확인해 주세요\n" + p); }
}
static std::string join(const std::string& d, const std::string& n) { return d.back() == '/' ? d + n : d + "/" + n; }
static std::vector<std::string> files_in(const std::string& d) { std::vector<std::string> v; if (DIR* h = opendir(d.c_str())) { while (dirent* e = readdir(h)) { const std::string n = e->d_name; if (n[0] != '.' && is_file(join(d, n))) v.push_back(n); } closedir(h); } std::sort(v.begin(), v.end()); return v; }
static std::string lower(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
static std::string ext(const std::string& n) { const size_t p = n.rfind('.'); return p == std::string::npos ? "" : lower(n.substr(p)); }
std::string mb(uint64_t n) { char t[32]; snprintf(t, sizeof t, n % 1048576 ? "%.1fMB" : "%.0fMB", n / 1048576.0); return t; }
// ---- zip ----
struct ZipItem { std::string name; uint32_t at, packed, size; int how; };
static std::vector<ZipItem> zip_list(FILE* f) {
    std::vector<ZipItem> v; if (fseek(f, 0, SEEK_END)) return v; const long n = ftell(f); const long k = std::min(n, 65557L); Bytes t(k); fseek(f, n - k, SEEK_SET); if (k < 22 || fread(&t[0], 1, k, f) != size_t(k)) return v; long e = k - 22; while (e >= 0 && g32(&t[e]) != 0x06054b50) e--; if (e < 0) return v;
    const uint32_t count = t[e + 10] | t[e + 11] << 8, size = g32(&t[e + 12]), at = g32(&t[e + 16]); if (size > 0x1000000 || uint64_t(at) + size > uint64_t(n)) return v; Bytes c(size); fseek(f, at, SEEK_SET); if (fread(c.data(), 1, size, f) != size) return v; size_t p = 0;
    for (uint32_t i = 0; i < count && p + 46 <= size && g32(&c[p]) == 0x02014b50; i++) { const size_t nl = c[p + 28] | c[p + 29] << 8, skip = 46 + nl + (c[p + 30] | c[p + 31] << 8) + (c[p + 32] | c[p + 33] << 8); if (p + 46 + nl > size) break; ZipItem z{std::string((char*)&c[p + 46], nl), g32(&c[p + 42]), g32(&c[p + 20]), g32(&c[p + 24]), (c[p + 8] & 1) ? -1 : c[p + 10] | c[p + 11] << 8}; if (z.size && z.name.back() != '/' && (z.how == 0 || z.how == 8)) v.push_back(z); p += skip; } return v;
}
static Bytes zip_read(FILE* f, const ZipItem& z, size_t want) {     // want: 앞에서부터 필요한 만큼만
    want = std::min<size_t>(want, z.size); uint8_t h[30]; if (fseek(f, z.at, SEEK_SET) || fread(h, 1, 30, f) != 30 || g32(h) != 0x04034b50) throw Fail("zip 파일이 손상됐습니다"); fseek(f, (h[26] | h[27] << 8) + (h[28] | h[29] << 8), SEEK_CUR); Bytes o(want); if (!z.how) { if (fread(o.data(), 1, want, f) != want) throw Fail("zip 파일이 손상됐습니다"); return o; }
    z_stream s{}; if (inflateInit2(&s, -15) != Z_OK) throw Fail("메모리가 부족합니다"); Bytes in(0x40000); size_t left = z.packed; s.next_out = o.data(); s.avail_out = want; int r = Z_OK;
    while (s.avail_out && r == Z_OK) { if (!s.avail_in) { const size_t n = fread(&in[0], 1, std::min(left, in.size()), f); if (!n) break; left -= n; s.next_in = &in[0]; s.avail_in = n; } r = inflate(&s, Z_NO_FLUSH); } const bool ok = !s.avail_out; inflateEnd(&s); if (!ok) throw Fail("zip 파일이 손상됐습니다"); return o;
}
// ---- 롬 ----
static int order(const uint8_t* d) { const uint32_t m = be32(d); return m == 0x80371240 ? 0 : m == 0x37804012 ? 1 : m == 0x40123780 ? 2 : -1; }
bool normalize_rom(Bytes& d) {      // 덤프 방식이 달라도 .z64 순서로 맞춘다
    if (d.size() < 0x1000) return false; const int k = order(&d[0]); if (k < 0) return false; if (k) d.resize(d.size() & ~size_t(3)); if (k == 1) for (size_t i = 0; i < d.size(); i += 2) std::swap(d[i], d[i + 1]); if (k == 2) for (size_t i = 0; i < d.size(); i += 4) { std::swap(d[i], d[i + 3]); std::swap(d[i + 1], d[i + 2]); } return true;
}
std::string rom_id(const uint8_t* d) { return std::string((const char*)d + 0x3B, 4); }
static uint8_t at_order(int k, uint32_t a, const std::function<int(uint32_t)>& get) { const int v = get(k == 1 ? a ^ 1 : k == 2 ? a ^ 3 : a); return v < 0 ? 0 : uint8_t(v); }
static const char* region(char c) { switch (c) { case 'J': return "일본판"; case 'E': return "북미판"; case 'P': return "유럽판"; case 'K': return "한국판"; default: return ""; } }
const Game* Catalog::find(const std::string& id) const { for (auto& g : games) if (g.id == id) return &g; return nullptr; }
Found scan_roms(const Catalog& c) {
    Found out; std::vector<std::string> seen;
    for (const std::string& dir : plat::rom_dirs()) for (const std::string& n : files_in(dir)) {
        const std::string x = ext(n); if (x != ".z64" && x != ".n64" && x != ".v64" && x != ".rom" && x != ".zip") continue; const std::string path = join(dir, n); if (std::find(seen.begin(), seen.end(), path) != seen.end()) continue; seen.push_back(path);
        Handle_ f(fopen(path.c_str(), "rb")); if (!f) continue;
        auto add = [&](const uint8_t* h, size_t size, const std::string& inner, const std::function<int(uint32_t)>& get) {
            const int k = order(h); if (k < 0) return; Bytes b(h, h + 0x40); b.resize(0x1000); normalize_rom(b); Rom r; r.path = path; r.inner = inner; r.file = inner.empty() ? n : inner.substr(inner.rfind('/') + 1); r.size = size; const std::string id = rom_id(&b[0]); r.game = c.find(id); r.where = region(id[3]); if (!r.game) { out.unknown++; return; }
            if (std::find(r.game->sizes.begin(), r.game->sizes.end(), size) == r.game->sizes.end()) { out.unknown++; return; } auto& m = r.game->patch.mark; r.korean = !m.empty(); for (auto& [a, v] : m) if (!get || at_order(k, a, get) != v) r.korean = false; out.roms.push_back(r); };
        uint8_t h[0x40];
        if (x == ".zip") { for (auto& z : zip_list(f.get())) if (z.size >= 0x100000 && z.size <= 0x4000000) try { const Bytes b = zip_read(f.get(), z, 0x40); add(&b[0], z.size, z.name, nullptr); } catch (const std::exception&) {} continue; }
        if (fread(h, 1, 0x40, f.get()) != 0x40) continue; uint64_t size = 0; is_file(path, &size); add(h, size, "", [&](uint32_t a) { return fseek(f.get(), a, SEEK_SET) ? -1 : fgetc(f.get()); });
    }
    auto rank = [&](const Rom& r) { return r.game - &c.games[0]; }; std::stable_sort(out.roms.begin(), out.roms.end(), [&](const Rom& a, const Rom& b) { return rank(a) < rank(b); }); return out;
}
static Bytes load_rom(const Rom& r) {
    Bytes d; if (r.inner.empty()) d = read_file(r.path); else { Handle_ f(fopen(r.path.c_str(), "rb")); if (!f) throw Fail("파일을 읽지 못했습니다\n" + r.path); bool ok = false; for (auto& z : zip_list(f.get())) if (z.name == r.inner) { d = zip_read(f.get(), z, z.size); ok = true; break; } if (!ok) throw Fail("zip 안에서 롬을 찾지 못했습니다"); }
    if (!normalize_rom(d)) throw Fail("N64 롬이 아닙니다"); return d;
}
// ---- 게임 목록 ----
static std::vector<std::string> split(const std::string& s, char c) { std::vector<std::string> v; size_t p = 0; while (p <= s.size()) { size_t e = s.find(c, p); if (e == std::string::npos) e = s.size(); if (e > p) v.push_back(s.substr(p, e - p)); p = e + 1; } return v; }
bool newer(const std::string& a, const std::string& b) { int x[3] = {}, y[3] = {}; sscanf(a.c_str(), "%d.%d.%d", x, x + 1, x + 2); sscanf(b.c_str(), "%d.%d.%d", y, y + 1, y + 2); for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] > y[i]; return false; }
bool safe_name(const std::string& n) { if (n.empty() || n.size() > 80 || n[0] == '.') return false; for (char c : n) if (!isalnum((unsigned char)c) && c != '.' && c != '_' && c != '-') return false; return true; }      // 받은 이름이 다른 폴더를 가리키지 못하게 한다
std::string sha_hex(const Bytes& b) { uint8_t h[32]; sha256(b.data(), b.size(), h); return hex(h, 32); }
std::string games_dir() { return plat::root() + "/games"; }
Catalog parse_catalog(const Bytes& b) {
    Catalog c; Game* g = nullptr; auto item = [](const std::string& v) { const auto p = split(v, '|'); Item i; if (p.size() == 3 && safe_name(p[0]) && p[2].size() == 64) { i.name = p[0]; i.size = uint32_t(strtoul(p[1].c_str(), nullptr, 10)); i.sha = p[2]; } return i; };
    for (const std::string& l : split(std::string(b.begin(), b.end()), '\n')) {
        if (l[0] == '[') { c.games.emplace_back(); g = &c.games.back(); g->id = l.substr(1, 4); g->raw = l + "\n"; continue; } const size_t q = l.find('='); if (q == std::string::npos) continue; const std::string k = l.substr(0, q), v = l.substr(q + 1); if (g) g->raw += l + "\n";
        if (!g) { if (k == "format") c.format = atoi(v.c_str()); else if (k == "app") c.app = v; else if (k == "app.file") c.base = item(v); else if (k == "source") c.source = v; else if (k == "filter") c.filter = v; else if (k == "personal") c.personal = v == "1"; continue; }
        auto num = [&](const std::string& s, int base = 10) { return strtoull(s.c_str(), nullptr, base); };
        if (k == "engine") g->engine = v; else if (k == "needs") g->needs = v; else if (k == "file.main") g->main = item(v); else if (k == "file.npdm") g->npdm = item(v); else if (k == "title") g->title = v; else if (k == "version") g->version = v; else if (k == "note") g->note = v; else if (k == "tip") g->tip = v; else if (k == "cover") g->cover = v; else if (k == "tid") g->tid = num(v, 16); else if (k == "size") g->sizes.push_back(num(v)); else if (k == "options") g->options = v == "1"; else if (k == "flags") g->flags = num(v); else if (k == "alias") g->alias = split(v, ',');
        else if (k == "pad") { const size_t t = v.find('|'); g->pad.push_back({v.substr(0, t), v.substr(t + 1)}); } else if (k == "patch.name") g->patch.name = v; else if (k == "patch.base") g->patch.base = v; else if (k == "patch.why") g->patch.why = v; else if (k == "patch.file") g->patch.files.push_back(v); else if (k == "patch.to") g->patch.to.push_back(num(v)); else if (k == "patch.mark") for (auto& m : split(v, ',')) g->patch.mark.push_back({uint32_t(num(m)), uint8_t(num(m.substr(m.find(':') + 1)))});
    }
    for (auto& x : c.games) if (!safe_name(x.engine) || x.id.size() != 4 || x.title.empty() || !x.tid || x.sizes.empty()) throw Fail("게임 목록이 손상됐습니다");
    return c;
}
Catalog load_catalog() {
    Catalog c = parse_catalog(read_file(plat::data() + "/games.txt")); if (c.games.empty()) throw Fail("프로그램 파일이 손상됐습니다");
    for (auto& n : files_in(games_dir())) { Bytes b; if (ext(n) != ".txt" || !try_read(games_dir() + "/" + n, b)) continue;
        try { Catalog u = parse_catalog(b); for (Game& x : u.games) { auto whole = [](const Item& i) { uint64_t size = 0; return !i.name.empty() && is_file(games_dir() + "/" + i.name, &size) && size == i.size; }; if (newer(x.needs, APP_VERSION) || !whole(x.main) || !whole(x.npdm)) continue;
            auto g = std::find_if(c.games.begin(), c.games.end(), [&](const Game& y) { return y.id == x.id; }); if (g == c.games.end()) { c.games.push_back(x); continue; } if (!newer(x.version, g->version)) continue; x.cover = g->cover; x.flags = g->flags; x.patch = g->patch; *g = x; } } catch (const Fail&) {} }       // 본인이 넣은 표지와 패치는 그대로 이어 쓴다
    return c;
}
static Bytes engine_file(const Game& g, const Item& i, const char* kind) {
    if (i.name.empty()) return read_file(plat::data() + "/" + g.engine + kind); const Bytes b = read_file(games_dir() + "/" + i.name); if (sha_hex(b) != i.sha) { remove((games_dir() + "/" + g.id + ".txt").c_str()); throw Fail("업데이트로 받은 파일이 손상됐습니다.\n업데이트에서 다시 받아 주세요."); } return b;
}
// ---- 사용자의 파일과 설정 ----
std::vector<PatchFile> list_patches() { std::vector<PatchFile> v; for (const std::string& d : {plat::root() + "/patches"}) for (auto& n : files_in(d)) { const std::string x = ext(n); if (x == ".xdelta" || x == ".bps" || x == ".ips" || x == ".vcdiff") v.push_back({d + "/" + n, n}); } return v; }
const PatchFile* chosen_patch(const Game& g, const Setup& s, const std::vector<PatchFile>& f) {
    if (s.patch == "none") return nullptr; if (s.patch != "auto") { for (auto& p : f) if (p.name == s.patch) return &p; }
    if (!g.patch.files.empty()) return nullptr; for (auto& p : f) { const std::string n = lower(p.name); if (n.find(lower(g.id)) != std::string::npos) return &p; for (auto& a : g.alias) if (n.find(a) != std::string::npos) return &p; } return nullptr;
}
void Settings::load() { Bytes b; if (try_read(plat::root() + "/settings.txt", b)) for (auto& l : split(std::string(b.begin(), b.end()), '\n')) { const size_t q = l.find('='); if (q != std::string::npos) v[l.substr(0, q)] = l.substr(q + 1); } }
void Settings::save() const { std::string s; for (auto& [k, x] : v) s += k + "=" + x + "\n"; const Bytes b(s.begin(), s.end()); try { write_file(plat::root() + "/settings.txt", {&b}); } catch (const std::exception&) {} }
Setup Settings::get(const Game& g) const { Setup s; auto f = [&](const char* k, std::string& o) { auto i = v.find(g.id + "." + k); if (i != v.end()) o = i->second; }; s.title = g.title; f("patch", s.patch); f("title", s.title); f("res", s.res); f("wide", s.wide); f("fx", s.fx); if (auto i = v.find("where"); i != v.end()) s.where = i->second; return s; }
std::string Settings::flag(const std::string& k) const { auto i = v.find(k); return i == v.end() ? "" : i->second; }
void Settings::flag(const std::string& k, const std::string& x) { v[k] = x; save(); }
void Settings::set(const Game& g, const Setup& s) { auto f = [&](const char* k, const std::string& o, const std::string& def) { if (o == def) v.erase(g.id + "." + k); else v[g.id + "." + k] = o; }; f("patch", s.patch, "auto"); f("title", s.title, g.title); f("res", s.res, "720"); f("wide", s.wide, "0"); f("fx", s.fx, ""); v["where"] = s.where; save(); }
std::string load_filter(const Catalog& c, std::string& name) {
    std::string path; for (auto& n : files_in(plat::root() + "/filter")) { const std::string x = ext(n); if (x == ".glsl" || x == ".glslp" || x == ".slang") { path = plat::root() + "/filter/" + n; name = n; if (x == ".glsl") break; } } if (path.empty() && !c.filter.empty()) { path = plat::data() + "/" + c.filter; name = c.filter; } if (path.empty()) { name = ""; return ""; }
    Bytes b; if (!try_read(path, b)) { name += " — 읽지 못했습니다"; return ""; } std::string t; for (char ch : b) if (ch != '\r') t += ch; auto has = [&](const char* s) { return t.find(s) != std::string::npos; };
    if (ext(name) == ".glslp" || ext(name) == ".slang" || has("#pragma stage")) { name += " — .glsl 본체가 아닙니다"; return ""; } if (!has("FRAGMENT") || !has("VERTEX") || !has("gl_Position")) { name += " — 쓸 수 없는 필터입니다"; return ""; } if (t.size() > 32768) { name += " — 너무 큽니다 (32KB까지)"; return ""; }
    for (size_t p = 0; (p = t.find("sampler2D", p)) != std::string::npos; p++) { const size_t ls = t.rfind('\n', p) + 1; const std::string l = t.substr(ls, t.find('\n', p) - ls); const size_t u = l.find("uniform"), cm = l.find("//"); if (u != std::string::npos && (cm == std::string::npos || cm > u) && l.find("Texture;") == std::string::npos) { name += " — 여러 단계 필터는 안 됩니다"; return ""; } } return t;
}
Keys load_keys(std::string& note) {
    note = "prod.keys가 없습니다"; for (auto& p : plat::key_files()) { Bytes b; if (!try_read(p, b)) continue; std::string miss; Keys k = parse_keys(std::string(b.begin(), b.end()), miss); if (k.ok) { note = ""; return k; } note = "prod.keys에 " + miss + "가 없습니다"; } return {};
}
// ---- 작업 ----
std::string Job::step() { std::lock_guard l(m); return now; }
void Job::say(const std::string& s, float p) { { std::lock_guard l(m); now = s; } progress = p; }
void Job::run() { try { go(); } catch (const Ask& a) { asked = true; ask = a; } catch (const std::bad_alloc&) { error = plat::enough_memory() ? "메모리가 부족합니다." : "메모리가 부족합니다.\n앨범이 아니라, R 버튼을 누른 채 게임을 실행해서\n홈브루 메뉴를 열어 주세요."; } catch (const std::exception& e) { error = e.what(); } done = true; }
static bool marked(const OwnPatch& p, const Bytes& d) { if (p.mark.empty()) return false; for (auto& [a, v] : p.mark) if (a >= d.size() || d[a] != v) return false; return true; }
static size_t steps_done(const OwnPatch& p, uint32_t crc) { for (size_t i = p.to.size(); i--;) if (p.to[i] && p.to[i] == crc) return i + 1; return 0; }
void Job::go() {
    const Game& g = *rom.game; const std::string R = plat::root(), D = plat::data(); const OwnPatch& own = g.patch; const PatchFile* pf = chosen_patch(g, set, patches); const bool use_own = !pf && !own.files.empty() && set.patch != "none"; auto own_file = [&](size_t i) { return read_file(D + "/" + own.files[i]); };
    std::string nofilter; const std::string filter = load_filter(*cat, nofilter); const bool fx = set.fx.empty() ? cat->personal : set.fx == "1"; const std::string conf = g.options ? "res=" + set.res + "\nwide=" + set.wide + (!filter.empty() && fx ? "\nfx=1" : "") + "\n" : "";
    Keys keys; if (work != Work::Run) { std::string n; keys = load_keys(n); if (!keys.ok) throw Fail(n + "\nLockpick_RCM으로 내 스위치의 키를 뽑으면\nSD카드의 switch 폴더에 생깁니다."); }
    if (work == Work::Install && plat::host_title() == g.tid) throw Fail("지금 이 게임 위에서 홈브루 메뉴를 열었습니다.\n다른 게임에서 R 버튼을 누른 채 실행해 주세요.");
    if (work == Work::Run && !plat::enough_memory()) throw Fail("앨범에서 연 홈브루 메뉴로는 실행할 수 없습니다.\nR 버튼을 누른 채 게임을 실행해서 열어 주세요.\n설치와 NSP 저장은 지금도 됩니다.");
    // 바로 하기: 지난번과 같은 재료면 만들어 둔 것을 그대로 쓴다
    const std::string run_nro = R + "/run/" + g.engine + ".nro", run_rom = R + "/run/" + g.engine + ".z64", stamp = R + "/run/" + g.engine + ".txt"; std::string key;
    if (work == Work::Run) { struct stat s{}; stat(rom.path.c_str(), &s); struct stat t{}; if (pf) stat(pf->path.c_str(), &t); key = std::string(APP_VERSION) + "|" + g.version + "|" + rom.path + "|" + rom.inner + "|" + std::to_string(s.st_size) + "|" + std::to_string((long long)s.st_mtime) + "|" + (pf ? pf->name + "|" + std::to_string((long long)t.st_mtime) + "|" + std::to_string(t.st_size) : use_own ? "own" : "none") + "|" + std::to_string(allow) + "|" + std::to_string(crc32_of((const uint8_t*)(conf + filter).data(), conf.size() + filter.size()));
        Bytes old; if (try_read(stamp, old) && std::string(old.begin(), old.end()) == key && is_file(run_nro) && is_file(run_rom)) { out = run_nro; note = run_rom; return; } }
    say("롬을 읽는 중", .02f); Bytes raw = load_rom(rom), made; bool ko = false; const uint32_t crc = crc32_of(raw.data(), raw.size());
    if (pf) {       // 사용자가 넣은 패치. 들어 있는 첫 패치 위에 덧입히는 것이면 그것부터 적용한다
        say("한글 패치를 입히는 중", .12f); const Bytes p = read_file(pf->path); std::string why; bool near = false;
        try { Patched r = patch_apply(p, raw); made = std::move(r.data); near = !r.exact; } catch (const Fail& e) { why = e.what(); }
        if (!own.base.empty() && (!why.empty() || near || !marked(own, made))) try { Patched r = patch_apply(p, steps_done(own, crc) ? raw : patch_apply(own_file(0), raw).data); if (r.exact && marked(own, r.data)) { made = std::move(r.data); why.clear(); near = false; } } catch (const Fail&) {}
        if (!why.empty()) { if (allow & 2) made = raw; else throw Ask{pf->name + "\n\n" + why + ".\n패치 없이 원본 그대로 계속할까요?", 2}; }
        else if (near && !(allow & 1)) throw Ask{pf->name + "\n\n패치가 기준으로 삼은 롬과 조금 다릅니다.\n그래도 입힐까요? 게임이 멈출 수 있습니다.", 1};
    } else if (use_own) {
        say("한글 패치를 입히는 중", .12f); const size_t n = own.files.size(), k = steps_done(own, crc); if (k == n || (n == 1 && marked(own, raw))) { ko = true; made = raw; note = "이미 한글 패치된 롬이라 그대로 썼습니다."; }
        else try { made = raw; for (size_t i = k; i < n; i++) { Patched r = patch_apply(own_file(i), made); if (!r.exact && !(n == 1 && marked(own, r.data))) throw Fail("이 롬에 맞지 않습니다"); made = std::move(r.data); } ko = true; } catch (const Fail&) { if (allow & 2) made = raw; else throw Ask{own.name + "\n\n" + (own.why.empty() ? "이 롬에는 들어 있는 한글 패치가 맞지 않습니다." : own.why) + "\n패치 없이 원본 그대로 계속할까요?", 2}; }
    } else made = std::move(raw);
    Bytes().swap(raw); if (!normalize_rom(made) || rom_id(&made[0]) != g.id) throw Fail("패치 결과가 " + g.title + " 롬이 아닙니다"); if (std::find(g.sizes.begin(), g.sizes.end(), made.size()) == g.sizes.end()) throw Fail("롬 크기가 다릅니다 (" + mb(made.size()) + ")");
    say("엔진을 준비하는 중", .25f); const Bytes engine = nso_with_slots(engine_file(g, g.main, ".main"), filter, conf, ko ? g.flags : 0); const GameInfo info{g.tid, set.title.empty() ? g.title : set.title, "루카", g.version};
    if (work == Work::Run) {
        mkdir((R + "/run").c_str(), 0777); remove(stamp.c_str()); { const Bytes n = nso_to_nro(engine, icon, make_nacp(info)); say("실행 준비 중", .35f); write_file(run_nro, {&n}); } write_file(run_rom, {&made}, [&](float p) { progress = .4f + p * .58f; }); const Bytes k(key.begin(), key.end()); write_file(stamp, {&k}); out = run_nro; note = run_rom; return;
    }
    say("설치할 파일을 만드는 중", .3f); const Package p = build_package(info, icon, engine, engine_file(g, g.npdm, ".npdm"), made, keys, [&](float q) { progress = .3f + q * .35f; }); Bytes().swap(made); uint64_t total = 0; for (auto* n : nsp_order(p)) total += n->data.size();
    if (work == Work::Install) { const bool nand = set.where == "nand"; const int64_t room = plat::free_space(nand); if (room >= 0 && uint64_t(room) < total + 0x1000000) throw Fail(std::string(nand ? "본체 저장 공간" : "SD카드") + "에 빈 공간이 모자랍니다.\n" + mb(total) + "쯤 필요합니다."); say("설치하는 중", .66f); plat::install(p, info, nand, [&](float q) { progress = .66f + q * .33f; }); progress = 1; return; }
    say("NSP를 저장하는 중", .66f); mkdir((R + "/nsp").c_str(), 0777); std::string safe; for (char c : info.title) if (!strchr("\\/:*?\"<>|", c) && (unsigned char)c >= 32) safe += c; if (safe.empty()) safe = g.id; uint8_t id[8]; for (int k = 0; k < 8; k++) id[k] = uint8_t(g.tid >> (56 - k * 8)); std::string t = hex(id, 8); for (auto& c : t) c = char(toupper(c));
    out = R + "/nsp/" + safe + " " + t + " v" + g.version + ".nsp"; const Bytes head = nsp_head(p); write_file(out, {&head, &p.prog.data, &p.control.data, &p.meta.data}, [&](float q) { progress = .66f + q * .33f; }); progress = 1;
}
