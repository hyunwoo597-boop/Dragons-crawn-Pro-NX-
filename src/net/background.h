#pragma once
// PS4NX: run work on its own thread without waiting for it. Horizon (Switch) has no pthread_detach, so there
// std::thread::detach() throws and ends the game; instead finished threads are joined on a later call.
#include <atomic>
#include <cstdio>
#include <exception>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace dcp::net {

template <typename F> void run_detached(F&& work) {
    auto guarded = [work = std::forward<F>(work)]() mutable {
        try {
            work();
        } catch (const std::exception& e) {
            std::printf("Background task failed: %s\n", e.what());
        } catch (...) {
            std::printf("Background task failed\n");
        }
    };
#ifdef __SWITCH__
    struct Job {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    static std::mutex mutex;
    static auto* jobs = new std::vector<Job>; // never destroyed: running threads at exit must not terminate
    auto done = std::make_shared<std::atomic<bool>>(false);
    std::thread thread([guarded = std::move(guarded), done]() mutable {
        guarded();
        done->store(true);
    });
    std::lock_guard<std::mutex> lock(mutex);
    for (auto it = jobs->begin(); it != jobs->end();) {
        if (it->done->load()) {
            it->thread.join();
            it = jobs->erase(it);
        } else {
            ++it;
        }
    }
    jobs->push_back({std::move(thread), std::move(done)});
#else
    std::thread(std::move(guarded)).detach();
#endif
}

} // namespace dcp::net
