#pragma once
#include <string>
struct NspDirs { std::string asset, save, data, log; bool save_ok = false; };
void nsp_env_open(NspDirs& d);
const char* nsp_env_note();
void nsp_env_commit(const std::string& path);
void nsp_env_close();
