#pragma once
#include <string>
struct NspDirs { std::string asset, save, data, log; bool save_ok = false; unsigned files = 0; };   // files: 프로그램 안의 파일을 연 결과 (0이면 잘 열림)
void nsp_env_open(NspDirs& d);
const char* nsp_env_note();
void nsp_env_commit(const std::string& path);
void nsp_env_close();
