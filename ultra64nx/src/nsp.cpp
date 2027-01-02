#include <algorithm>
#include "nsp.hpp"
void (*make_random)(uint8_t*, size_t) = nullptr;
Keys parse_keys(const std::string& t, std::string& missing) {
    auto get = [&](const char* name, uint8_t* out, size_t n) {
        const std::string want = name; size_t p = 0;
        while (p < t.size()) { size_t e = t.find_first_of("\r\n", p); if (e == std::string::npos) e = t.size(); std::string l = t.substr(p, e - p); p = e + 1;
            const size_t a = l.find_first_not_of(" \t"), q = l.find('='); if (a == std::string::npos || q == std::string::npos) continue; std::string k = l.substr(a, q - a); k.erase(k.find_last_not_of(" \t") + 1); if (k != want) continue;
            size_t v = l.find_first_not_of(" \t", q + 1); if (v == std::string::npos || l.size() - v < n * 2) return false;
            for (size_t i = 0; i < n; i++) { int x = 0; for (int j = 0; j < 2; j++) { const char c = l[v + i * 2 + j]; const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; if (d < 0) return false; x = x * 16 + d; } out[i] = uint8_t(x); } return true; }
        return false; };
    Keys k; const bool a = get("header_key", k.header, 32), b = get("key_area_key_application_00", k.area, 16); missing = !a ? "header_key" : !b ? "key_area_key_application_00" : ""; k.ok = a && b; return k;
}
static void set_npdm_title(Bytes& n, uint64_t tid) {
    const uint32_t aci = n.size() > 0x80 ? g32(&n[0x70]) : 0, acid = n.size() > 0x80 ? g32(&n[0x78]) : 0;
    if (!aci || aci + 0x40 > n.size() || acid + 0x240 > n.size() || memcmp(&n[0], "META", 4) || memcmp(&n[aci], "ACI0", 4) || memcmp(&n[acid + 0x200], "ACID", 4)) throw Fail("권한 파일(npdm)이 이상합니다");
    p64(&n[aci + 0x10], tid); if (tid < g64(&n[acid + 0x210]) || tid > g64(&n[acid + 0x218])) { p64(&n[acid + 0x210], tid); p64(&n[acid + 0x218], tid); }
}
struct File { std::string name; const uint8_t* d; size_t n; };
static Bytes pfs0(const std::vector<File>& f) {
    size_t names = 0, body = 0; for (auto& x : f) { names += x.name.size() + 1; body += x.n; } const size_t st = align(names, 0x20), tab = 0x10 + f.size() * 0x18, head = tab + st; Bytes b(head + body);
    memcpy(&b[0], "PFS0", 4); p32(&b[4], f.size()); p32(&b[8], st); size_t at = 0, so = 0;
    for (size_t i = 0; i < f.size(); i++) { uint8_t* e = &b[0x10 + i * 0x18]; p64(e, at); p64(e + 8, f[i].n); p32(e + 16, so); memcpy(&b[tab + so], f[i].name.data(), f[i].name.size()); so += f[i].name.size() + 1; memcpy(&b[head + at], f[i].d, f[i].n); at += f[i].n; }
    return b;
}
class RomFs {     // 폴더 없이 뿌리에 파일만 둔다
public:
    explicit RomFs(std::vector<File> v) : f(std::move(v)) {
        std::sort(f.begin(), f.end(), [](const File& a, const File& b) { return a.name < b.name; }); const size_t n = f.size(); std::vector<uint32_t> ent(n); at.resize(n); size_t data = 0, fs = 0;
        for (size_t i = 0; i < n; i++) { data = align(data, 16); at[i] = data; data += f[i].n; ent[i] = fs; fs += 0x20 + align(f[i].name.size(), 4); }
        const size_t dhc = 3, fhc = count(n), dt = dhc * 4, fh = dt + 0x18, ft = fh + fhc * 4; tab = align(data + 0x200, 4); t.assign(ft + fs, 0); memset(&t[0], 255, dt); memset(&t[fh], 255, fhc * 4);
        for (size_t i = 0; i < n; i++) { uint8_t *e = &t[ft + ent[i]], *h = &t[fh + hash(0, f[i].name) % fhc * 4]; p32(e, 0); p32(e + 4, i + 1 < n ? ent[i + 1] : ~0u); p64(e + 8, at[i]); p64(e + 16, f[i].n); memcpy(e + 24, h, 4); p32(h, ent[i]); p32(e + 28, f[i].name.size()); memcpy(e + 32, f[i].name.data(), f[i].name.size()); }
        p32(&t[dt + 4], ~0u); p32(&t[dt + 8], ~0u); p32(&t[dt + 12], n ? ent[0] : ~0u); uint8_t* h = &t[hash(0, "") % dhc * 4]; memcpy(&t[dt + 16], h, 4); p32(h, 0);
        const uint64_t H[10] = {0x50, tab, dhc * 4, tab + dt, 0x18, tab + fh, fhc * 4, tab + ft, fs, 0x200}; for (int i = 0; i < 10; i++) p64(head + i * 8, H[i]);
    }
    size_t size() const { return tab + t.size(); }
    void write(uint8_t* o) const { memcpy(o, head, 0x50); for (size_t i = 0; i < f.size(); i++) memcpy(o + 0x200 + at[i], f[i].d, f[i].n); memcpy(o + tab, t.data(), t.size()); }
private:
    static size_t count(size_t n) { if (n < 3) return 3; if (n < 19) return n | 1; for (;; n++) { bool ok = true; for (int p : {2, 3, 5, 7, 11, 13, 17}) if (n % p == 0) ok = false; if (ok) return n; } }
    static uint32_t hash(uint32_t par, const std::string& n) { uint32_t h = par ^ 123456789; for (unsigned char c : n) { h = h >> 5 | h << 27; h ^= c; } return h; }
    std::vector<File> f; std::vector<uint64_t> at; size_t tab = 0; Bytes t; uint8_t head[0x50];
};
// ---- NCA ----
constexpr size_t BS = 0x4000, PB = 0x8000;
struct Geo { uint64_t lo[6], hds[6], pad[6], total; };
static Geo geometry(uint64_t size) { Geo g{}; g.hds[5] = size; g.pad[5] = align(size, BS); for (int i = 4; i >= 0; i--) g.hds[i] = g.pad[i] = align(g.pad[i + 1] / BS * 32, BS); for (int i = 1; i < 6; i++) g.lo[i] = g.lo[i - 1] + g.hds[i - 1]; g.total = g.lo[5] + g.pad[5]; return g; }
struct Pfs { uint64_t ht, off, total; explicit Pfs(size_t n) { ht = (n + PB - 1) / PB * 32; off = align(ht, 0x4000); total = align(off + n, 512); } };
struct Writer {
    Bytes h; uint8_t key[16]; Aes* w; int n = 0;
    Writer(int type, uint64_t tid) : h(0xC00) { memcpy(&h[0x200], "NCA3", 4); h[0x205] = uint8_t(type); p64(&h[0x210], tid); h[0x21D] = 17; h[0x21E] = 12; make_random(key, 16); w = new Aes(key); }
    ~Writer() { delete w; } Writer(const Writer&) = delete;
    void section(uint64_t a, uint64_t b) { uint8_t* e = &h[0x240 + n++ * 16]; p32(e, a / 512); p32(e + 4, b / 512); e[8] = 1; }
    void pfs(int i, uint8_t* o, const Bytes& p, uint64_t abs) {      // 평문을 쓰고 표를 만든 뒤 그 자리에서 암호화
        const Pfs l(p.size()); for (size_t k = 0; k * PB < p.size(); k++) sha256(&p[k * PB], std::min(PB, p.size() - k * PB), o + k * 32); memcpy(o + l.off, p.data(), p.size());
        uint8_t* f = &h[0x400 + i * 512]; f[0] = 2; f[2] = 1; f[3] = 2; f[4] = 3; sha256(o, l.ht, f + 8); p32(f + 0x28, PB); p32(f + 0x2C, 2); p64(f + 0x38, l.ht); p64(f + 0x40, l.off); p64(f + 0x48, p.size()); aes_ctr(*w, abs, o, l.total);
    }
    void ivfc(int i, uint8_t* o, const RomFs& r, const Geo& g, uint64_t abs, const std::function<void(size_t)>& tick) {
        r.write(o + g.lo[5]);
        for (int l = 5; l > 0; l--) for (size_t k = 0, m = g.pad[l] / BS; k < m; k++) { sha256(o + g.lo[l] + k * BS, BS, o + g.lo[l - 1] + k * 32); if (l == 5 && k % 128 == 127) tick(128 * BS); }
        uint8_t *f = &h[0x400 + i * 512], *v = f + 8; f[0] = 2; f[3] = 3; f[4] = 3; memcpy(v, "IVFC", 4); p32(v + 4, 0x20000); p32(v + 8, 0x20); p32(v + 12, 7); for (int l = 0; l < 6; l++) { uint8_t* e = v + 16 + l * 0x18; p64(e, g.lo[l]); p64(e + 8, g.hds[l]); p32(e + 16, 14); } sha256(o, g.pad[0], v + 0xC0);
        const uint64_t end = align(g.total, 512); for (uint64_t p = 0; p < end; p += 0x200000) { const size_t m = std::min<uint64_t>(0x200000, end - p); aes_ctr(*w, abs + p, o + p, m); tick(m); }
    }
    void finish(const Keys& k, uint8_t* out, uint64_t size) { p64(&h[0x208], size); for (int i = 0; i < n; i++) sha256(&h[0x400 + i * 512], 512, &h[0x280 + i * 32]); memcpy(&h[0x320], key, 16); const Aes a(k.area); for (int i = 0; i < 4; i++) a.block(&h[0x300 + i * 16], &h[0x300 + i * 16]); aes_xts(k.header, &h[0], h.size()); memcpy(out, h.data(), h.size()); }
};
static const char* ICONS[16] = {"AmericanEnglish", "BritishEnglish", "Japanese", "French", "German", "LatinAmericanSpanish", "Spanish", "Italian", "Dutch", "CanadianFrench", "Portuguese", "Russian", "Korean", "TraditionalChinese", "SimplifiedChinese", "BrazilianPortuguese"};
constexpr uint32_t LANGS = 0xbff | 1 << 12;
static void text(uint8_t* d, std::string s, size_t cap) { if (s.size() > cap - 1) { size_t n = cap - 1; while (n && (s[n] & 0xC0) == 0x80) n--; s.resize(n); } memcpy(d, s.data(), s.size()); }   // 글자 중간에서 자르지 않는다
Bytes make_nacp(const GameInfo& j) {
    Bytes n(0x4000); for (int l = 0; l < 16; l++) { text(&n[l * 0x300], j.title, 0x200); text(&n[l * 0x300 + 0x200], j.author, 0x100); }
    static const uint8_t rate[12] = {0x0C, 0xFF, 0xFF, 0x0A, 0xFF, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0D, 0x0D};
    p32(&n[0x3024], 0x100); p32(&n[0x302C], LANGS); p32(&n[0x3034], 0x10000); p64(&n[0x3038], j.tid); memcpy(&n[0x3040], rate, 12); memset(&n[0x304C], 255, 0x14);
    text(&n[0x3060], j.version, 0x10); p64(&n[0x3070], j.tid + 0x1000); p64(&n[0x3078], j.tid); p32(&n[0x3080], SAVE_SIZE); p32(&n[0x3088], JOURNAL_SIZE); p64(&n[0x30B0], j.tid); n[0x30F0] = 2; return n;
}
static File file(const std::string& n, const Bytes& b) { return {n, b.data(), b.size()}; }
Package build_package(const GameInfo& j, const Bytes& icon, const Bytes& main, const Bytes& npdm_in, const Bytes& rom, const Keys& keys, const Progress& progress) {
    Package out; Bytes npdm = npdm_in; set_npdm_title(npdm, j.tid); const Bytes exe = pfs0({file("main", main), file("main.npdm", npdm)}); const Pfs el(exe.size()); const RomFs r({file("rom.z64", rom)}); const Geo g = geometry(r.size());
    const uint64_t s1 = 0xC00 + el.total, size = s1 + align(g.total, 512), work = g.pad[5] + align(g.total, 512) + size; uint64_t done = 0; auto tick = [&](size_t n) { done += n; if (progress) progress(std::min(1.f, float(done) / work)); };
    {
        Writer w(0, j.tid); Bytes& b = out.prog.data; b.assign(size, 0); w.pfs(0, &b[0xC00], exe, 0xC00); w.section(0xC00, s1); w.ivfc(1, &b[s1], r, g, s1, tick); w.section(s1, size); w.finish(keys, &b[0], size);
        Sha s; for (uint64_t p = 0; p < size; p += 0x200000) { const size_t n = std::min<uint64_t>(0x200000, size - p); s.update(&b[p], n); tick(n); } s.digest(out.prog.hash); out.prog.type = 1;
    }
    {
        const Bytes nacp = make_nacp(j); std::vector<File> cf{file("control.nacp", nacp)}; for (int l = 0; l < 16; l++) if (LANGS >> l & 1) cf.push_back(file(std::string("icon_") + ICONS[l] + ".dat", icon)); const RomFs c(cf); const Geo cg = geometry(c.size()); const uint64_t n = 0xC00 + align(cg.total, 512);
        Writer w(2, j.tid); Bytes& b = out.control.data; b.assign(n, 0); w.ivfc(0, &b[0xC00], c, cg, 0xC00, [](size_t) {}); w.section(0xC00, n); w.finish(keys, &b[0], n); sha256(&b[0], n, out.control.hash); out.control.type = 3;
    }
    {
        Bytes c(0xC0); p64(&c[0], j.tid); c[0xC] = 0x80; c[0xE] = 0x10; c[0x10] = 2; p64(&c[0x20], j.tid + 0x800); int i = 0;
        for (const Nca* x : {&out.prog, &out.control}) { uint8_t* e = &c[0x30 + i++ * 0x38]; memcpy(e, x->hash, 32); memcpy(e + 32, x->hash, 16); p32(e + 48, uint32_t(x->data.size())); e[52] = uint8_t(x->data.size() >> 32); e[54] = x->type; }
        uint8_t id[8]; for (int k = 0; k < 8; k++) id[k] = uint8_t(j.tid >> (56 - k * 8)); const Bytes p = pfs0({file("Application_" + hex(id, 8) + ".cnmt", c)}); const uint64_t n = 0xC00 + Pfs(p.size()).total;
        Writer w(1, j.tid); Bytes& b = out.meta.data; b.assign(n, 0); w.pfs(0, &b[0xC00], p, 0xC00); w.section(0xC00, n); w.finish(keys, &b[0], n); sha256(&b[0], n, out.meta.hash); out.meta.type = 0;
    }
    if (progress) progress(1); return out;
}
std::array<const Nca*, 3> nsp_order(const Package& p) { return {&p.prog, &p.control, &p.meta}; }
Bytes nsp_head(const Package& p) {
    const size_t tab = 0x10 + 3 * 0x18, head = align(tab + 37 + 37 + 42, 0x20); Bytes o(head); memcpy(&o[0], "PFS0", 4); p32(&o[4], 3); p32(&o[8], head - tab); uint64_t at = 0; size_t so = 0, i = 0;
    for (const Nca* x : nsp_order(p)) { uint8_t* e = &o[0x10 + i++ * 0x18]; const std::string n = x->name(); p64(e, at); p64(e + 8, x->data.size()); p32(e + 16, so); memcpy(&o[tab + so], n.data(), n.size()); at += x->data.size(); so += n.size() + 1; } return o;
}
