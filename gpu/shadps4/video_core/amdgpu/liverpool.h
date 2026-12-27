// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdlib>

#include <condition_variable>
#include <deque>
#include <coroutine>
#include <exception>
#include <mutex>
#include <semaphore>
#include <span>
#include <thread>
#include <vector>
#include <queue>

#include "common/assert.h"
#include "common/slot_vector.h"
#include "common/types.h"
#include "common/unique_function.h"
#include "video_core/amdgpu/cb_db_extent.h"
#include "video_core/amdgpu/regs.h"

namespace VideoCore {
class RasterizerBackend;
}

namespace Libraries::VideoOut {
struct VideoOutPort;
}

namespace AmdGpu {

union PM4Header;

struct Liverpool {
    static constexpr u32 GfxQueueId = 0u;
    static constexpr u32 NumGfxRings = 1u;     // actually 2, but HP is reserved by system software
    static constexpr u32 NumComputePipes = 7u; // actually 8, but #7 is reserved by system software
    static constexpr u32 NumQueuesPerPipe = 8u;
    static constexpr u32 NumComputeRings = NumComputePipes * NumQueuesPerPipe;
    static constexpr u32 NumTotalQueues = NumGfxRings + NumComputeRings;
    static_assert(NumTotalQueues < 64u); // need to fit into u64 bitmap for ffs

    enum ContextRegs : u32 {
        DbZInfo = 0xA010,
        CbColor0Base = 0xA318,
        CbColor1Base = 0xA327,
        CbColor2Base = 0xA336,
        CbColor3Base = 0xA345,
        CbColor4Base = 0xA354,
        CbColor5Base = 0xA363,
        CbColor6Base = 0xA372,
        CbColor7Base = 0xA381,
        CbColor0Cmask = 0xA31F,
        CbColor1Cmask = 0xA32E,
        CbColor2Cmask = 0xA33D,
        CbColor3Cmask = 0xA34C,
        CbColor4Cmask = 0xA35B,
        CbColor5Cmask = 0xA36A,
        CbColor6Cmask = 0xA379,
        CbColor7Cmask = 0xA388,
    };

    Regs regs{};
    std::array<CbDbExtent, NUM_COLOR_BUFFERS> last_cb_extent{};
    CbDbExtent last_db_extent{};
    /// dcp: register blocks written since the last draw handed to the draw recording thread
    /// (Rasterizer::PostDraw sends them along).
    RegDirty pipe_dirty;
    /// PS4NX (OpenGL): lets a draw see that nothing but its vertices changed since the draw before it. `draw_state`
    /// moves when a register takes a new value or a packet does anything else than set registers or draw; the user
    /// data of the vertex and pixel stage (pointers and small constants) are counted apart.
    struct StateGenerations {
        u64 draw_state{1};
        u64 vs_user_data{1};
        u64 ps_user_data{1};
        u32 last_packet{}; ///< opcode of the last packet that moved draw_state (diagnostics)
    };
    StateGenerations generations;
    /// Registers with a new value since SettleRegisters, and what they held then. The game sets a default state and
    /// then the real one before many draws: what counts is whether they differ at the draw.
    struct ChangedRegister {
        u32 word;
        u32 before;
    };
    std::array<ChangedRegister, 96> changed_registers;
    u32 num_changed_registers{};
    std::vector<u32> register_epochs = std::vector<u32>(Regs::NumRegs); ///< settled_epoch: already in the list
    u32 settled_epoch{1};
    void SettleRegisters() {
        num_changed_registers = 0;
        ++settled_epoch;
    }
    /// The first register that differs from its settled value, or -1.
    s32 FirstDifferentRegister() const {
        for (u32 i = 0; i < num_changed_registers; ++i) {
            if (regs.reg_array[changed_registers[i].word] != changed_registers[i].before) {
                return s32(changed_registers[i].word);
            }
        }
        return -1;
    }
    void NoteChangedRegister(u32 word, u32 before);
    /// Guest memory the constant engine gave a new content since SettleMemory. It writes descriptor tables and
    /// constants between draws, nearly always to fresh addresses, but the same address can come around again.
    struct WrittenRange {
        VAddr begin;
        VAddr end;
    };
    std::array<WrittenRange, 16> written_ranges;
    u32 num_written_ranges{};
    bool written_overflow{};
    void NoteMemoryWrite(VAddr address, u64 size);
    void SettleMemory() {
        num_written_ranges = 0;
        written_overflow = false;
    }
    bool AnyMemoryWritten() const {
        return num_written_ranges != 0 || written_overflow;
    }
    bool MemoryWritten(VAddr address, u64 size) const {
        for (u32 i = 0; i < num_written_ranges; ++i) {
            if (address < written_ranges[i].end && written_ranges[i].begin < address + size) {
                return true;
            }
        }
        return written_overflow;
    }
    void NoteStatePacket(u32 opcode) {
        ++generations.draw_state;
        generations.last_packet = opcode;
    }
    void ApplyTrackedRegisterPacket(const PM4Header* header);
    /// dcp: fence writes handed to the draw recording thread and not yet done there: a
    /// WaitRegMem on one of them is met in stream order without waiting for that thread.
    struct PendingFence {
        VAddr address;
        u64 data;
        u32 num_bytes;
        u64 position;
    };
    std::deque<PendingFence> pending_fences;
    void NotePendingFences(const auto& event);
    bool PendingFenceValue(VAddr address, u32& value);
    void NotePendingWrite(const struct PM4CmdWriteData& write_data, u32 num_bytes);
    /// dcp: running checksum of graphics-register packets (see ApplyGraphicsRegisterPacket).
    u64 gfx_reg_checksum{};
    /// Top-level graphics submissions, numbered for the draw preparation workers.
    static constexpr u64 NoSeq = ~0ull;
    u64 gfx_submit_seq{};
    static u64 HashRegisterPacket(u64 checksum, const u32* words, u32 count);
    /// `dirty` (draw-preparation scanner) records the register blocks written.
    static void ApplyGraphicsRegisterPacket(Regs& regs, const PM4Header* header, u64& checksum,
                                            RegDirty* dirty = nullptr);

public:
    explicit Liverpool();
    ~Liverpool();

    void SubmitGfx(std::span<const u32> dcb, std::span<const u32> ccb);
    void SubmitAsc(u32 gnm_vqid, std::span<const u32> acb);

    /// Returns the number of this frame's end (1, 2, ...), for WaitFramesDone.
    u64 SubmitDone() noexcept {
        std::scoped_lock lk{submit_mutex};
        mapped_queues[GfxQueueId].ccb_buffer_offset = 0;
        mapped_queues[GfxQueueId].dcb_buffer_offset = 0;
        submit_done = true;
        const u64 index = ++dones_requested;
        done_marks[index % done_marks.size()] = gfx_submitted;
        submit_cv.notify_one();
        return index;
    }

    /// Odin Sphere: waits until everything submitted before frame end `index` (one of the last few) is processed,
    /// whatever was submitted since. Its labels are written then and its command buffers no longer read.
    void WaitFramesDone(u64 index) {
        std::unique_lock lk{submit_mutex};
        while (gfx_retired < done_marks[index % done_marks.size()]) {
            done_cv.wait_for(lk, std::chrono::milliseconds(5));
        }
    }

    void WaitGpuIdle() noexcept {
        std::unique_lock lk{submit_mutex};
        submit_cv.wait(lk, [this] { return num_submits == 0; });
    }

    /// dcp: also the draw recording thread and the fences it deferred are done (see
    /// work_retired). sceGnmSubmitDone does not block the guest when this is true.
    bool IsGpuIdle() const {
        return num_submits == 0 && work_retired;
    }

    void SetVoPort(Libraries::VideoOut::VideoOutPort* port) {
        vo_port = port;
    }

    void BindRasterizer(VideoCore::RasterizerBackend* rasterizer_) {
        rasterizer = rasterizer_;
    }

    template <bool wait_done = false>
    void SendCommand(auto&& func) {
        if constexpr (wait_done) {
            std::binary_semaphore sem{0};
            {
                std::scoped_lock lk{submit_mutex};
                command_queue.emplace([&sem, &func] {
                    func();
                    sem.release();
                });
                ++num_commands;
                submit_cv.notify_one();
            }
            sem.acquire();
        } else {
            std::scoped_lock lk{submit_mutex};
            command_queue.emplace(std::move(func));
            ++num_commands;
            submit_cv.notify_one();
        }
    }

    void ReserveCopyBufferSpace() {
        GpuQueue& gfx_queue = mapped_queues[GfxQueueId];
        std::scoped_lock lk(gfx_queue.m_access);
        constexpr size_t GfxReservedSize = 2_MB >> 2;
        gfx_queue.ccb_buffer.reserve(GfxReservedSize);
        gfx_queue.dcb_buffer.reserve(GfxReservedSize);
    }

    inline ComputeProgram& GetCsRegs() {
        return mapped_queues[curr_qid].cs_state;
    }

    struct AscQueueInfo {
        static constexpr size_t Pm4BufferSize = 1024;
        VAddr map_addr;
        u32* read_addr;
        u32 ring_size_dw;
        u32 pipe_id;
        std::array<u32, Pm4BufferSize> tmp_packet;
        u32 tmp_dwords;
    };
    Common::SlotVector<AscQueueInfo> asc_queues{};

    std::thread::id GetGpuCommandProcessorThread() {
        return gpu_id;
    }

#if defined(__linux__) || defined(_WIN32)
    u32 GetGpuCommandProcessorThreadId() {
        return gpu_tid;
    }
#endif

private:
    struct Task {
        struct promise_type {
            auto get_return_object() {
                Task task{};
                task.handle = std::coroutine_handle<promise_type>::from_promise(*this);
                return task;
            }
            static constexpr std::suspend_always initial_suspend() noexcept {
                // We want the task to be suspended at start
                return {};
            }
            static constexpr std::suspend_always final_suspend() noexcept {
                return {};
            }
            void unhandled_exception() {
                try {
                    std::rethrow_exception(std::current_exception());
                } catch (const std::exception& e) {
                    UNREACHABLE_MSG("Unhandled exception: {}", e.what());
                }
            }
            void return_void() {}
            struct empty {};
            std::suspend_always yield_value(empty&&) {
                return {};
            }
        };

        using Handle = std::coroutine_handle<promise_type>;
        Handle handle;
    };

    using CmdBuffer = std::pair<std::span<const u32>, std::span<const u32>>;
    CmdBuffer CopyCmdBuffers(std::span<const u32> dcb, std::span<const u32> ccb);
    Task ProcessGraphics(std::span<const u32> dcb, std::span<const u32> ccb, u64 seq = NoSeq);
    Task ProcessCeUpdate(std::span<const u32> ccb);
    template <bool is_indirect = false>
    Task ProcessCompute(std::span<const u32> acb, u32 vqid);

    void ProcessCommands();
    void Process(std::stop_token stoken);

    struct GpuQueue {
        std::mutex m_access{};
        std::atomic<u32> dcb_buffer_offset;
        std::atomic<u32> ccb_buffer_offset;
        std::vector<u32> dcb_buffer;
        std::vector<u32> ccb_buffer;
        std::queue<Task::Handle> submits{};
        ComputeProgram cs_state{};
    };
    std::array<GpuQueue, NumTotalQueues> mapped_queues{};
    u32 num_mapped_queues{1u}; // GFX is always available

    VAddr indirect_args_addr{};
    u32 num_counter_pairs{};
    u64 pixel_counter{};

    struct ConstantEngine {
        void Reset() {
            ce_count = 0;
            de_count = 0;
            ce_compare_count = 0;
        }

        [[nodiscard]] u32 Diff() const {
            ASSERT_MSG(ce_count >= de_count, "DE counter is ahead of CE");
            return ce_count - de_count;
        }

        u32 ce_compare_count{};
        u32 ce_count{};
        u32 de_count{};
        static std::array<u8, 48_KB> constants_heap;
    } cblock{};

    VideoCore::RasterizerBackend* rasterizer{};
    Libraries::VideoOut::VideoOutPort* vo_port{};
    const bool guest_markers_enabled;
    std::jthread process_thread{};
    std::atomic<u32> num_submits{};
    /// dcp: false from a submission until its draws and deferred fences are done (stage A
    /// decrements num_submits once it has decoded a submission, before that). Under
    /// submit_mutex with num_submits.
    std::atomic<bool> work_retired{true};
    std::atomic<u32> num_commands{};
    std::atomic<bool> submit_done{};
    std::mutex submit_mutex;
    std::condition_variable_any submit_cv;
    u64 dones_requested{};
    u64 dones_processed{};
    u64 gfx_submitted{};                ///< graphics submissions so far, and those finished
    u64 gfx_retired{};
    std::array<u64, 8> done_marks{};    ///< gfx_submitted at the last frame ends
    std::condition_variable_any done_cv;
    std::queue<Common::UniqueFunction<void>> command_queue{};
    std::thread::id gpu_id;
#if defined(__linux__) || defined(_WIN32)
    u32 gpu_tid{};
#endif
    s32 curr_qid{-1};
};

} // namespace AmdGpu
