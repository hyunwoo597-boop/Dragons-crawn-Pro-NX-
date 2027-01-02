// 온라인 업데이트: 새로 포팅한 게임의 엔진, 고친 엔진, 앱 자체. 롬과 한글 패치는 다루지 않는다
#pragma once
#include <atomic>
#include <mutex>
#include "lib.hpp"
struct Change { enum Kind { Same, New, Engine, App, NeedApp } kind; std::string title, from, to; uint64_t size = 0; const Game* game = nullptr; };
class Update {
public:
    std::atomic<float> progress{0}; std::atomic<bool> done{false}, stop{false}; std::string error; Catalog feed; std::vector<Change> list; bool restart = false; int added = 0, renewed = 0;
    void check(const Catalog& now); void apply();        // 둘 다 다른 스레드에서 돈다
    std::string step(); int count() const; uint64_t bytes() const;
private:
    std::mutex m; std::string now_; void say(const std::string& s, float p); Bytes take(const Item& i, float a, float b);
};
