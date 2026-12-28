// SPDX-License-Identifier: GPL-2.0-or-later
// PS4NX: the half-resolution copies of the game's 4096 atlases (Switch), without the frame waiting for the SD card.
//  - HalfMemory keeps the copies used last in memory: an atlas that comes back (a character, a stage seen a minute ago)
//    needs neither the SD card nor the untiling of its 16 MiB.
//  - HalfLoader reads or makes a copy on a thread of its own. The atlas is shown whole until it is there.
#pragma once

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>
#include "common/types.h"

namespace OpenGL {

/// Bytes in pieces small enough for the general heap: big blocks come from the arena the textures themselves need.
class PiecedBytes {
public:
    static constexpr size_t Piece = 128 * 1024;
    bool Assign(const u8* data, size_t size) {
        pieces.clear();
        bytes = 0;
        for (size_t at = 0; at < size; at += Piece) {
            const size_t n = std::min(Piece, size - at);
            std::unique_ptr<u8[]> piece{new (std::nothrow) u8[n]};
            if (!piece) {
                pieces.clear();
                return false;
            }
            std::memcpy(piece.get(), data + at, n);
            pieces.push_back(std::move(piece));
        }
        bytes = size;
        return true;
    }
    [[nodiscard]] size_t Size() const { return bytes; }
    [[nodiscard]] size_t Count() const { return pieces.size(); }
    [[nodiscard]] const u8* Data(size_t piece) const { return pieces[piece].get(); }
    [[nodiscard]] size_t Length(size_t piece) const { return std::min(Piece, bytes - piece * Piece); }

private:
    std::vector<std::unique_ptr<u8[]>> pieces;
    size_t bytes{};
};

/// The copies used last, by the hash of the whole texture in guest memory. The render thread's alone.
class HalfMemory {
public:
    const PiecedBytes* Find(u64 key) {
        for (auto it = items.begin(); it != items.end(); ++it) {
            if (it->key != key) continue;
            items.splice(items.begin(), items, it);
            return &items.front().data;
        }
        return nullptr;
    }
    void Put(u64 key, const u8* data, size_t size, size_t limit) {
        if (Find(key) || size > limit) return;
        Trim(limit - size);
        Item item{key, {}};
        if (!item.data.Assign(data, size)) {
            Trim(0);
            return;
        }
        items.push_front(std::move(item));
        total += size;
    }
    void Trim(size_t limit) {
        while (total > limit) {
            total -= items.back().data.Size();
            items.pop_back();
        }
    }
    [[nodiscard]] size_t Bytes() const { return total; }

private:
    struct Item {
        u64 key;
        PiecedBytes data;
    };
    std::list<Item> items; ///< the one used last first
    size_t total{};
};

struct HalfJob {
    u64 id{};
    u64 address{};         ///< the image's place in the texture map; it may be gone when the job is done
    u64 memory_key{};
    u64 key{};
    u32 out_columns{}, out_rows{};
    bool bc3{};
    std::vector<u8> source; ///< tightly packed blocks when the copy has to be made; empty: it is on the SD card
    std::vector<u8> out;
    bool ok{};
};

class HalfLoader {
public:
    using Run = std::function<void(HalfJob&)>; ///< fills out and ok, on the loader's thread
    HalfLoader(Run run_, std::function<void()> on_start_) : run{std::move(run_)}, on_start{std::move(on_start_)} {}
    ~HalfLoader() {
        {
            std::scoped_lock lock{mutex};
            stop = true;
        }
        wake.notify_all();
        if (thread.joinable()) thread.join();
    }
    /// The job's id, never 0.
    u64 Submit(HalfJob&& job) {
        std::scoped_lock lock{mutex};
        if (!thread.joinable()) thread = std::thread([this] { Loop(); });
        job.id = ++last_id;
        waiting.push_back(std::move(job));
        ++unfinished;
        wake.notify_all();
        return last_id;
    }
    /// One finished job, if there is any.
    bool Take(HalfJob& job) {
        std::scoped_lock lock{mutex};
        if (finished.empty()) return false;
        job = std::move(finished.front());
        finished.pop_front();
        --unfinished;
        return true;
    }
    /// Submitted and not yet taken.
    u32 Unfinished() {
        std::scoped_lock lock{mutex};
        return unfinished;
    }

private:
    void Loop() {
        if (on_start) on_start();
        std::unique_lock lock{mutex};
        while (true) {
            wake.wait(lock, [this] { return stop || !waiting.empty(); });
            if (stop) return;
            HalfJob job = std::move(waiting.front());
            waiting.pop_front();
            lock.unlock();
            run(job);
            std::vector<u8>().swap(job.source);
            lock.lock();
            finished.push_back(std::move(job));
        }
    }
    Run run;
    std::function<void()> on_start;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<HalfJob> waiting, finished;
    std::thread thread;
    u64 last_id{};
    u32 unfinished{};
    bool stop{};
};

/// Two helpers and the caller share the rows of one big texture. The helpers go before the game's own threads for the
/// few milliseconds it takes: those wait for this frame anyway.
class BandPool {
public:
    explicit BandPool(std::function<void(int)> on_start_) : on_start{std::move(on_start_)} {}
    ~BandPool() {
        {
            std::scoped_lock lock{mutex};
            stop = true;
        }
        wake.notify_all();
        for (std::thread& t : helpers) t.join();
    }
    /// work(band) for 0 <= band < count, all done on return.
    void Run(u32 count, const std::function<void(u32)>& work_) {
        std::unique_lock lock{mutex};
        if (helpers.empty())
            for (int k = 0; k < 2; ++k) helpers.emplace_back([this, k] { Helper(k); });
        work = &work_;
        bands = count;
        next = 0;
        ++round;
        wake.notify_all();
        Take(lock);
        done.wait(lock, [this] { return busy == 0; });
        work = nullptr;
    }

private:
    void Take(std::unique_lock<std::mutex>& lock) {
        while (next < bands) {
            const u32 band = next++;
            const auto* const now = work;
            ++busy;
            lock.unlock();
            (*now)(band);
            lock.lock();
            --busy;
        }
        if (busy == 0) done.notify_all();
    }
    void Helper(int k) {
        if (on_start) on_start(k);
        std::unique_lock lock{mutex};
        u64 seen = 0;
        while (true) {
            wake.wait(lock, [&] { return stop || (round != seen && next < bands) ; });
            if (stop) return;
            seen = round;
            Take(lock);
        }
    }
    std::function<void(int)> on_start;
    std::mutex mutex;
    std::condition_variable wake, done;
    std::vector<std::thread> helpers;
    const std::function<void(u32)>* work{};
    u32 bands{}, next{}, busy{};
    u64 round{};
    bool stop{};
};

} // namespace OpenGL
