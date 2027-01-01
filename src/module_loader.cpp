// 이름으로 엔진 기능 찾기
#include <cstring>
#include "module_loader.hpp"
uintptr_t ob_module_base;
extern const ObImport ob_imports[], game_imports[]; extern const size_t ob_import_count, game_import_count;
void* ob_find_import(const char* n) { for (size_t i = 0; i < game_import_count; i++) if (!strcmp(game_imports[i].name, n)) return game_imports[i].addr; for (size_t i = 0; i < ob_import_count; i++) if (!strcmp(ob_imports[i].name, n)) return ob_imports[i].addr; return nullptr; }
