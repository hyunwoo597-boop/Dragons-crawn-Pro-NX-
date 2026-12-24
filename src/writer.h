#pragma once
#include <cstddef>
#include <string>
// 파일 끝에 덧붙이기를 뒤에서 처리한다 (게임 스레드가 SD카드를 기다리지 않게)
void ob_append_later(const std::string& path, std::string data);
void ob_write_later(const std::string& path, std::string data);   // 파일을 새로 쓴다
void ob_writer_start(const std::string& log_path);
void ob_writer_flush();   // 지금까지 쌓인 것을 바로 쓴다 (끝낼 때)
