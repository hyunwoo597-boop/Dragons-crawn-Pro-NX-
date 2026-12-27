// SPDX-License-Identifier: GPL-2.0-or-later
// PS4NX: a short clip of the player's own, shown once before the start pictures: intro.mjpg (JPEG pictures one after the
// other, 30 a second) and, beside it, intro.wav (48 kHz, stereo, 16 bit). The pictures are decoded ahead on several threads;
// one that is not ready in time is left out, so the clip keeps step with its sound.
#pragma once

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace dcp::intro {

constexpr double kFramesPerSecond = 30.0;
constexpr size_t kMostFrames = 300; // ten seconds

// Where each picture starts and how long it is.
inline std::vector<std::pair<size_t, size_t>> SplitPictures(const std::vector<uint8_t>& file) {
    std::vector<std::pair<size_t, size_t>> out;
    size_t start = 0;
    bool open = false;
    for (size_t i = 0; i + 1 < file.size() && out.size() < kMostFrames; ++i) {
        if (file[i] != 0xFF) continue;
        if (!open && file[i + 1] == 0xD8) {
            start = i++;
            open = true;
        } else if (open && file[i + 1] == 0xD9) { // a 0xFF inside a picture's data is always followed by 0
            out.push_back({start, i + 2 - start});
            open = false;
            ++i;
        }
    }
    return out;
}

// The samples of a 48 kHz stereo 16-bit WAV; empty when it is something else.
inline std::vector<int16_t> WavSamples(const std::vector<uint8_t>& f) {
    const auto u16 = [&](size_t at) { return uint32_t(f[at] | f[at + 1] << 8); };
    const auto u32 = [&](size_t at) { return u16(at) | u16(at + 2) << 16; };
    if (f.size() < 44 || std::memcmp(f.data(), "RIFF", 4) || std::memcmp(f.data() + 8, "WAVE", 4)) return {};
    bool right = false;
    for (size_t at = 12; at + 8 <= f.size();) {
        const size_t size = std::min<size_t>(u32(at + 4), f.size() - at - 8);
        if (!std::memcmp(f.data() + at, "fmt ", 4) && size >= 16)
            right = u16(at + 8) == 1 && u16(at + 10) == 2 && u32(at + 12) == 48000 && u16(at + 22) == 16;
        if (!std::memcmp(f.data() + at, "data", 4)) {
            if (!right) return {};
            std::vector<int16_t> out(std::min<size_t>(size / 4, 480000) * 2);
            std::memcpy(out.data(), f.data() + at + 8, out.size() * 2);
            return out;
        }
        at += 8 + size + (size & 1);
    }
    return {};
}

// Decodes pictures 0, 1, 2 ... a few ahead of the one on screen.
class Decoder {
public:
    using Decode = std::function<uint8_t*(size_t frame)>; // null when it cannot be read
    using Free = std::function<void(uint8_t*)>;

    Decoder(size_t frames, int threads, Decode decode, Free free, std::function<void(int)> on_thread = {})
        : slots_(frames), decode_(std::move(decode)), free_(std::move(free)) {
        for (int k = 0; k < threads; ++k)
            workers_.emplace_back([this, k, on_thread] {
                if (on_thread) on_thread(k);
                Work();
            });
    }
    ~Decoder() {
        {
            std::scoped_lock lock{mutex_};
            stop_ = true;
        }
        wake_.notify_all();
        for (std::thread& t : workers_) t.join();
        for (Slot& s : slots_)
            if (s.pixels) free_(s.pixels);
    }
    // Waits until the first pictures are there.
    void WaitAhead() {
        std::unique_lock lock{mutex_};
        wake_.wait(lock, [&] {
            for (size_t i = 0; i < std::min(kAhead / 2, slots_.size()); ++i)
                if (!slots_[i].ready) return false;
            return true;
        });
    }
    // The newest decoded picture up to `wanted`, the caller's to free; null when nothing newer than the last one is ready.
    uint8_t* Take(size_t wanted) {
        std::scoped_lock lock{mutex_};
        wanted = std::min(wanted, slots_.size() - 1);
        uint8_t* best = nullptr;
        for (size_t i = shown_; i <= wanted; ++i) {
            if (!slots_[i].pixels) continue;
            if (best) free_(best);
            best = std::exchange(slots_[i].pixels, nullptr);
            shown_ = i + 1;
        }
        wanted_ = std::max(wanted_, wanted);
        wake_.notify_all();
        return best;
    }

private:
    static constexpr size_t kAhead = 8;
    struct Slot {
        uint8_t* pixels = nullptr;
        bool ready = false;
    };
    void Work() {
        std::unique_lock lock{mutex_};
        while (true) {
            wake_.wait(lock, [&] { return stop_ || next_ >= slots_.size() || next_ < wanted_ + kAhead; });
            if (stop_ || next_ >= slots_.size()) return;
            // Late: pictures whose time has passed are not worth decoding, except the last one, which stays on screen.
            if (next_ < wanted_) next_ = std::min(wanted_, slots_.size() - 1);
            const size_t i = next_++;
            lock.unlock();
            uint8_t* pixels = decode_(i);
            lock.lock();
            slots_[i].ready = true;
            if (i >= shown_) slots_[i].pixels = pixels;
            else if (pixels) free_(pixels);
            wake_.notify_all();
        }
    }
    std::vector<Slot> slots_;
    Decode decode_;
    Free free_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::vector<std::thread> workers_;
    size_t next_ = 0, shown_ = 0, wanted_ = 0;
    bool stop_ = false;
};

} // namespace dcp::intro
