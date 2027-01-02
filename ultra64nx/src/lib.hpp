// 지원하는 게임 목록, SD카드에서 찾은 롬, 사용자의 설정, 그리고 실제 작업(패치 -> 만들기)
#pragma once
#include <atomic>
#include <map>
#include <mutex>
#include "bytes.hpp"
#include "nsp.hpp"
struct OwnPatch { std::string name, base, why; std::vector<std::string> files; std::vector<uint32_t> to; std::vector<std::pair<uint32_t, uint8_t>> mark; };   // 개인용에만 들어 있는 패치. files를 차례로 입히고 to는 그때마다의 결과 검사값
struct Game { std::string id, engine, title, version, note, tip, cover; uint64_t tid = 0; std::vector<uint32_t> sizes; bool options = false; uint32_t flags = 0; std::vector<std::string> alias; std::vector<std::pair<std::string, std::string>> pad; OwnPatch patch; };
struct Catalog { std::vector<Game> games; std::string version, source, filter; bool personal = false; const Game* find(const std::string& id) const; };
Catalog load_catalog();
struct Rom { std::string path, inner, file; uint32_t size = 0; const Game* game = nullptr; bool korean = false; std::string where; };      // inner: zip 안의 이름
struct Found { std::vector<Rom> roms; int unknown = 0; };
Found scan_roms(const Catalog& c);
struct PatchFile { std::string path, name; };
std::vector<PatchFile> list_patches();
struct Setup { std::string patch = "auto", title, res = "720", wide = "0", fx = "", where = "sd"; };     // patch: auto, none 또는 패치 파일 이름
class Settings { public: void load(); void save() const; Setup get(const Game& g) const; void set(const Game& g, const Setup& s); private: std::map<std::string, std::string> v; };
const PatchFile* chosen_patch(const Game& g, const Setup& s, const std::vector<PatchFile>& files);      // 패치 폴더에서 쓸 파일. 없으면 nullptr (들어 있는 패치를 쓰거나 안 쓴다)
std::string load_filter(const Catalog& c, std::string& name);    // 쓸 수 있는 필터 본체. 없으면 빈 글이고 name에 까닭
Keys load_keys(std::string& note);
struct Ask { std::string text; int which; };                     // 사용자에게 물어봐야 이어 갈 수 있다. which: Job::allow에 더할 값
enum class Work { Run, Install, Nsp };
struct Job {
    Work work; const Catalog* cat; Rom rom; Setup set; std::vector<PatchFile> patches; Bytes icon; int allow = 0;      // allow 1: 조금 다른 롬에도 패치, 2: 패치 없이 원본 그대로
    std::atomic<float> progress{0}; std::atomic<bool> done{false}; std::string error, note, out; bool asked = false; Ask ask;
    std::string step(); void run();
private:
    std::mutex m; std::string now; void say(const std::string& s, float p); void go();
};
Bytes read_file(const std::string& path); bool try_read(const std::string& path, Bytes& out); void write_file(const std::string& path, std::initializer_list<const Bytes*> parts, const Progress& p = nullptr); bool is_file(const std::string& p, uint64_t* size = nullptr);
bool normalize_rom(Bytes& d); std::string rom_id(const uint8_t* d);
std::string mb(uint64_t n);
