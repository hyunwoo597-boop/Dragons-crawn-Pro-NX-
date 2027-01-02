#include <cstdio>
#include "bytes.hpp"
#include "plat.hpp"
void app_run();
int main() {
    std::string e; if (!plat::init(e)) { plat::quit(); return 1; } try { app_run(); } catch (const std::exception& x) { printf("[오류] %s\n", x.what()); } plat::quit(); return 0;
}
