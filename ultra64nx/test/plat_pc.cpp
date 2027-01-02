// PC 시험용: 단추 글(U_KEYS)대로 누르고 화면을 그림 파일로 남긴다. 글자: a b x y u d l r + 단추, '.' 한 장 쉬기, 'w' 작업이 끝날 때까지, '!' 화면 저장, 'T가로,세로;' 누르기
#include <cstdio>
#include <cstdlib>
#include <png.h>
#include <random>
#include <sys/stat.h>
#include <thread>
#include "../src/plat.hpp"
#include "../src/gfx.hpp"
#include "../src/net.hpp"
static std::string env(const char* n, const char* d) { const char* v = getenv(n); return v ? v : d; }
static std::string keys; static size_t at; static int wait_n, shot; static std::vector<uint32_t> last; static bool working; static std::vector<Bytes> held;
static Bytes slurp(const std::string& p) { Bytes b; if (FILE* f = fopen(p.c_str(), "rb")) { fseek(f, 0, SEEK_END); b.resize(ftell(f)); rewind(f); if (fread(b.data(), 1, b.size(), f) != b.size()) b.clear(); fclose(f); } return b; }
namespace plat {
bool init(std::string&) { setvbuf(stdout, nullptr, _IOLBF, 0); keys = env("U_KEYS", "..!"); make_random = [](uint8_t* d, size_t n) { static uint8_t c = 0; uint8_t h[32]; c++; sha256(&c, 1, h); memcpy(d, h, n); }; return true; }
void quit() {}
bool poll(Input& in) {
    in = {}; std::this_thread::sleep_for(std::chrono::milliseconds(working ? 10 : 5)); if (wait_n) { wait_n--; return true; } if (at >= keys.size()) return false; const char c = keys[at];
    if (c == 'w') { if (!working) at++; return true; } at++; wait_n = 30;
    if (c == '!') { png_image p{}; p.version = PNG_IMAGE_VERSION; p.width = 1280; p.height = 720; p.format = PNG_FORMAT_RGBA; char n[256]; snprintf(n, sizeof n, "%s/s%02d.png", env("U_SHOT", "/tmp/u").c_str(), shot++); png_image_write_to_file(&p, n, 0, last.data(), 0, nullptr); wait_n = 0; return true; }
    if (c == 'T') { int x, y, n = 0; sscanf(&keys[at], "%d,%d;%n", &x, &y, &n); at += n; in.tap = true; in.x = x; in.y = y; return true; }
    in.down = c == 'a' ? A : c == 'b' ? B : c == 'x' ? X : c == 'y' ? Y : c == 'u' ? UP : c == 'd' ? DOWN : c == 'l' ? LEFT : c == 'r' ? RIGHT : c == '+' ? uint32_t(PLUS) : c == '-' ? uint32_t(MINUS) : 0u; return true;
}
void present(const uint32_t* p) { last.assign(p, p + 1280 * 720); }
std::string root() { return env("U_ROOT", "/tmp/u/sd/switch/Ultra64NX"); } std::string data() { return env("U_DATA", "/tmp/u/data"); }
std::vector<std::string> rom_dirs() { return {root() + "/roms"}; } std::vector<std::string> key_files() { return {root() + "/../prod.keys"}; }
std::vector<Font> fonts() { static const Bytes b = slurp("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"); return {{b.data(), b.size(), 1}}; }
int installed(uint64_t t, std::string& v) { char p[300]; snprintf(p, sizeof p, "%s/../../inst/%016llX.txt", root().c_str(), (unsigned long long)t); const Bytes b = slurp(p); v.assign(b.begin(), b.end()); return !b.empty(); }
bool enough_memory() { return !getenv("U_ALBUM"); } uint64_t host_title() { return strtoull(env("U_HOST", "0").c_str(), nullptr, 16); } int64_t free_space(bool) { return atoll(env("U_FREE", "8000000000").c_str()); }
void install(const Package& p, const GameInfo& g, bool nand, const Progress& pr) { if (getenv("U_SLOW")) { pr(.4f); std::this_thread::sleep_for(std::chrono::seconds(2)); } if (getenv("U_IFAIL")) throw Fail("설치하지 못했습니다 (2005-0005)"); const std::string d = root() + "/../../inst"; mkdir(d.c_str(), 0777); char n[40]; snprintf(n, sizeof n, "/%016llX", (unsigned long long)g.tid); FILE* f = fopen((d + n + ".nsp").c_str(), "wb"); const Bytes h = nsp_head(p); fwrite(h.data(), 1, h.size(), f); for (auto* x : nsp_order(p)) { fwrite(x->data.data(), 1, x->data.size(), f); pr(.5f); } fclose(f); f = fopen((d + n + ".txt").c_str(), "w"); fputs(g.version.c_str(), f); fclose(f); printf("[설치] %s %s %s\n", g.title.c_str(), n + 1, nand ? "본체" : "SD"); }
Online::Online() { if (getenv("U_OFF")) throw Fail("인터넷에 연결돼 있지 않습니다.\n스위치의 인터넷 설정을 확인해 주세요."); } Online::~Online() {} std::string feed() { return env("U_FEED", "file:///tmp/u/feed/"); } std::string self() { return env("U_SELF", "/tmp/u/self.nro"); } void drop_data() { printf("[자료 놓기]\n"); }
bool launch(const std::string& n, const std::string& r) { printf("[실행] %s %s\n", n.c_str(), r.c_str()); return true; } bool keyboard(const std::string&, std::string& t) { t = env("U_TYPE", "바꾼 이름"); return true; } void busy(bool on) { working = on; }
}
// 그림은 PIL로 읽고 쓴다 (이 PC에는 libjpeg 개발 파일이 없다)
static Bytes pipe(const std::string& py, const Bytes& in) { FILE* f = fopen("/tmp/u/pin", "wb"); fwrite(in.data(), 1, in.size(), f); fclose(f); if (system(("python3 -c '" + py + "'").c_str())) return {}; return slurp("/tmp/u/pout"); }
Image decode_image(const Bytes& f) { const Bytes o = pipe("from PIL import Image;import struct;i=Image.open(\"/tmp/u/pin\").convert(\"RGBA\");open(\"/tmp/u/pout\",\"wb\").write(struct.pack(\"<2I\",*i.size)+i.tobytes())", f); Image im; if (o.size() < 8) return im; im.w = g32(&o[0]); im.h = g32(&o[4]); im.px.resize(im.w * im.h); memcpy(im.px.data(), &o[8], im.px.size() * 4); return im; }
Bytes encode_jpeg(const Image& im, int q) { Bytes b(im.px.size() * 4); memcpy(&b[0], im.px.data(), b.size()); char t[300]; snprintf(t, sizeof t, "from PIL import Image;Image.frombytes(\"RGBA\",(%d,%d),open(\"/tmp/u/pin\",\"rb\").read()).convert(\"RGB\").save(\"/tmp/u/pout\",\"JPEG\",quality=%d)", im.w, im.h, q); return pipe(t, b); }
Bytes http_get(const std::string& url, size_t cap, const std::atomic<bool>& stop, const Progress& p) {
    if (const char* d = getenv("U_NETSLOW")) for (int i = 0; i < atoi(d) && !stop; i++) { if (p) p(i / atof(d)); std::this_thread::sleep_for(std::chrono::milliseconds(10)); } if (stop) throw Fail("멈췄습니다");
    if (system(("curl -sfL --max-time 60 -o /tmp/u/net '" + url + "'").c_str())) throw Fail("업데이트 서버에 연결하지 못했습니다.\n인터넷 연결을 확인해 주세요."); Bytes b = slurp("/tmp/u/net"); printf("[받기] %s %zu\n", url.substr(url.rfind('/') + 1).c_str(), b.size()); if (b.size() > cap) throw Fail("너무 큽니다"); return b;
}
