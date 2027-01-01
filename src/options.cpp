// 제작기가 NSP에 적어 둔 설정 읽기 (한 줄에 이름=값)
#include <cstdio>
#include <cstdlib>
#include <string>
#include "game.hpp"
struct ConfigSlot { char mark[16]; unsigned cap, len; char text[8192]; }; extern "C" volatile ConfigSlot ob_config_slot;
std::string game_option(const char* name) {
    static const std::string all = [] { const unsigned n = ob_config_slot.len; std::string s = "\n"; if (n && n <= sizeof ob_config_slot.text) for (unsigned i = 0; i < n; i++) s += ob_config_slot.text[i];
#ifndef __SWITCH__
        if (const char* e = getenv("OB_OPTIONS")) { s += e; for (char& c : s) if (c == ',') c = '\n'; }
#endif
        return s + "\n"; }();
    const std::string k = std::string("\n") + name + "="; const size_t a = all.find(k); if (a == all.npos) return ""; const size_t b = a + k.size(); return all.substr(b, all.find('\n', b) - b);
}
