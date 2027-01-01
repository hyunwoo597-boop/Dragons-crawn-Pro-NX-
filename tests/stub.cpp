// 변환기만 시험할 때 쓰는 빈 게임 정보
#include "game.hpp"
#include "live.hpp"
extern const bool live_preempt = false;
extern const GameInfo game = {"test", "test", "test", "TEST", "TEST"};
extern const LiveHook live_hooks[] = {{"", 0, ""}}; extern const size_t live_hook_count = 0;
