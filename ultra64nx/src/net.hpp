// 인터넷에서 파일 받기 (https만). 스위치와 시험은 net_curl.cpp, PC 화면 시험은 test/plat_pc.cpp
#pragma once
#include <atomic>
#include "bytes.hpp"
void net_open(), net_close();       // 받기 전과 뒤에 한 번씩. 다음에 켜질 게임에 연결이 남지 않게 닫는다
Bytes http_get(const std::string& url, size_t cap, const std::atomic<bool>& stop, const Progress& p = nullptr);      // cap보다 크면 받지 않는다. 안 되면 Fail
