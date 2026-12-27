// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later
// Executes Liverpool's draws through OpenGL on the GPU command thread, which owns the context.
#pragma once

#include <array>
#include <atomic>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <tsl/robin_map.h>
#include "video_core/amdgpu/regs.h"
#include "video_core/renderer_backend.h"
#include "video_core/renderer_opengl/gl_api.h"
#include "video_core/renderer_opengl/gl_draw_batch.h"
#include "video_core/renderer_opengl/gl_capabilities.h"
#include "video_core/renderer_opengl/gl_guest_watch.h"
#include "video_core/renderer_opengl/gl_shader_cache.h"
#include "video_core/renderer_opengl/gl_state.h"
#include "video_core/renderer_opengl/gl_stream_ring.h"
#include "video_core/renderer_opengl/gl_texture_cache.h"

namespace AmdGpu {
struct Liverpool;
}

namespace Core {
class MemoryManager;
}

namespace OpenGL {

#ifdef __SWITCH__
struct NxProfTicks {
    std::atomic<u64> draw{};
    std::atomic<u64> refresh{};
    std::atomic<u64> gl_draw{};
    std::atomic<u64> swap{};
    std::atomic<u64> shd{};
    std::atomic<u64> tgt{};
    std::atomic<u64> stg{};
    std::atomic<u64> vtx{};
    std::atomic<u64> cmt{};
    std::atomic<u64> st{};
    std::atomic<u64> cs{};       // DispatchDirect: compute emulated on the CPU
    std::atomic<u64> cs_count{}; // dispatches
    std::atomic<u64> present{};  // PrepareFrame + Show, swap included
    std::atomic<u64> draw_count{};
    std::atomic<u64> half_read{};  // big textures' half-resolution copies read from the SD card, on the GPU thread
    std::atomic<u64> half_reads{};
    std::atomic<u64> repeats{};     // draws that kept the whole state of the draw before them
    std::atomic<u64> repeats_ps{};  // ... and its textures and pixel constants too
    std::atomic<u64> stg_vs{};      // the vertex stage's share of stg
    std::atomic<u64> buffers{};     // constant buffers looked at, kept without reading them, bytes read
    std::atomic<u64> buffers_kept{};
    std::atomic<u64> buffer_bytes{};
    std::atomic<u64> textures{};    // textures looked up, and kept
    std::atomic<u64> textures_kept{};
    std::atomic<u64> batches{};     // merged draws issued, the guest draws in them, and the time that took
    std::atomic<u64> batched{};
    std::atomic<u64> batch_time{};
    std::atomic<u64> gpu_after{};   // how long the GPU was still busy with a frame after all of it was sent
    std::atomic<u64> gpu_frames{};
    std::atomic<u64> gpu_late{};    // ... by more than 4 ms
};
inline NxProfTicks g_nx_prof;
inline u64 NxTick() {
    u64 v;
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(v));
    return v;
}
/// For counters only the GPU thread writes: no exclusive load/store pair per draw.
inline void NxAdd(std::atomic<u64>& counter, u64 amount) {
    counter.store(counter.load(std::memory_order_relaxed) + amount, std::memory_order_relaxed);
}
struct NxProfScope {
    std::atomic<u64>& bucket;
    u64 t0 = NxTick();
    ~NxProfScope() {
        bucket.fetch_add(NxTick() - t0, std::memory_order_relaxed);
    }
};
// PS4NX: what each stage cost since the reader's last call, in milliseconds. Each reader (the diagnostic panel, the log)
// keeps its own last values, so one does not take the other's time.
struct NxProfMs {
    float draw, gl_draw, shd, tgt, stg, vtx, cmt, st, cs, swap, present, refresh, half_read, gpu_after;
    u64 cs_count, draw_count, half_reads, repeats, repeats_ps, batches, batched, buffers, buffers_kept, textures, textures_kept,
        gpu_frames, gpu_late;
};
struct NxProfReader {
    u64 last[32]{};
    NxProfMs Take() {
        u64 freq;
        __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
        const float to_ms = freq ? 1000.0f / float(freq) : 0.0f;
        const auto delta = [&](int i, const std::atomic<u64>& bucket) {
            const u64 now = bucket.load(std::memory_order_relaxed), d = now - last[i];
            last[i] = now;
            return d;
        };
        const auto take = [&](int i, const std::atomic<u64>& bucket) { return float(delta(i, bucket)) * to_ms; };
        NxProfMs out{};
        out.draw = take(0, g_nx_prof.draw);
        out.gl_draw = take(1, g_nx_prof.gl_draw);
        out.shd = take(2, g_nx_prof.shd);
        out.tgt = take(3, g_nx_prof.tgt);
        out.stg = take(4, g_nx_prof.stg);
        out.vtx = take(5, g_nx_prof.vtx);
        out.cmt = take(6, g_nx_prof.cmt);
        out.st = take(7, g_nx_prof.st);
        out.cs = take(8, g_nx_prof.cs);
        out.swap = take(9, g_nx_prof.swap);
        out.present = take(10, g_nx_prof.present);
        out.refresh = take(11, g_nx_prof.refresh);
        out.half_read = take(12, g_nx_prof.half_read);
        out.cs_count = delta(13, g_nx_prof.cs_count);
        out.draw_count = delta(14, g_nx_prof.draw_count);
        out.half_reads = delta(15, g_nx_prof.half_reads);
        out.gpu_after = take(16, g_nx_prof.gpu_after);
        out.repeats = delta(17, g_nx_prof.repeats);
        out.repeats_ps = delta(18, g_nx_prof.repeats_ps);
        out.batches = delta(19, g_nx_prof.batches);
        out.batched = delta(20, g_nx_prof.batched);
        out.buffers = delta(21, g_nx_prof.buffers);
        out.buffers_kept = delta(22, g_nx_prof.buffers_kept);
        out.textures = delta(23, g_nx_prof.textures);
        out.textures_kept = delta(24, g_nx_prof.textures_kept);
        out.gpu_frames = delta(25, g_nx_prof.gpu_frames);
        out.gpu_late = delta(26, g_nx_prof.gpu_late);
        return out;
    }
};
#endif

class Rasterizer final : public VideoCore::RasterizerBackend {
public:
    Rasterizer(AmdGpu::Liverpool* liverpool, const Capabilities& capabilities);
    ~Rasterizer() override;

    void Draw(bool is_indexed, u32 index_offset, const Vulkan::PreparedDraw* prepared) override;
    void DrawIndirect(bool is_indexed, VAddr arg_address, u32 offset, u32 size, u32 max_count,
                      VAddr count_address, u16 vertex_sgpr_offset,
                      u16 instance_sgpr_offset) override;
    void DispatchDirect() override;
    void DispatchIndirect(VAddr address, u32 offset, u32 size) override;

    bool HostMarkersEnabled() const override {
        return false;
    }
    void ScopeMarkerBegin(const std::string_view&, bool) override {}
    void ScopeMarkerEnd(bool) override {}
    void ScopedMarkerInsertColor(const std::string_view&, const u32, bool) override {}

    void FillBuffer(VAddr address, u32 num_bytes, u32 value, bool is_gds) override;
    void CopyBuffer(VAddr dst, VAddr src, u32 num_bytes, bool dst_gds, bool src_gds) override;
    u32 ReadDataFromGds(u32 gds_offset) override;
    bool InvalidateMemory(VAddr address, u64 size, bool assume_locks) override;
    void WaitHostCopies() override {}

    /// The command stream is about to do something other than draw: what was gathered goes first.
    void DrainDrawPipe(u32 reason, u32, const char*) override;
    bool RunInOrder(OrderedTask task, const void* data, u32 size, u64 toggle) override;
    [[nodiscard]] u64 DrawPipeHead() const override {
        return 0;
    }
    [[nodiscard]] bool DrawPipeReached(u64) const override {
        return true;
    }
    [[nodiscard]] bool DrawPipeIdle() const override {
        return true;
    }
    void RetireSubmission() override {}
    void NotePendingGpuWrite(VAddr, u64) override {}
    void WaitDeferredSignals() override {}
    void SignalAfterHostCopies(std::function<void()> signal) override {
        signal();
    }
    void ProcessDownloadImages() override {}

    void MapMemory(VAddr, u64) override {}
    void RegisterMemory(VAddr, u64) override {}
    void UnmapMemory(VAddr addr, u64 size) override;

    u64 Flush() override;
    void Finish() override;
    void OnSubmit() override;

    Vulkan::DrawPreparation* DrawPreparationOrNull() override {
        return nullptr;
    }

    TextureCache& GetTextureCache() {
        return texture_cache;
    }
    GlState& State() {
        return state;
    }
    u64 Draws() const {
        return draws;
    }
    u64 DrawsReachingGl() const {
        return draws_reaching_gl;
    }
    /// Plain state for the presenter's own passes.
    void ResetState();
    void OnFlip();
    void BeginDrawTrace(const char* path, u32 frame_num);
    void EndDrawTrace(const char* shaders_path);

private:
    /// As far as the guest's index buffer is mapped.
    struct GuestIndices {
        VAddr address;
        u32 count;
        u32 size;
    };
    struct AttachedTargets {
        std::array<Image*, AmdGpu::NUM_COLOR_BUFFERS> color{};
        Image* depth{};
    };

    /// The state the previous draw left bound (see Repeats).
    struct LastDraw {
        bool valid{};
        bool indexed{};
        GraphicsProgram* program{};
        u64 draw_state{};
        u64 vs_user_data{};
        u64 ps_user_data{};
        u64 ring_epoch{};
        TextureCache::BindEpoch images{};
    };
    LastDraw last_draw{};
    /// Draws gathered with the state of last_draw, not issued yet.
    DrawBatch batch;
    GraphicsProgram* batch_program{};
    /// What the pixel stage of the last draw had bound: descriptors and constants themselves, since the game puts them
    /// at a new address for every draw. Empty when a stage uses something that cannot be compared this way.
    std::vector<u32> bound_ps;
    std::vector<u32> wanted_ps;
    static void DescribeBindings(const Shader::Info& info, std::vector<u32>& out);
    /// Whether the constant engine rewrote the tables a stage's descriptors came from, or its constant buffers.
    bool TablesRewritten(const Shader::Info& info) const;
    bool BuffersRewritten(const Shader::Info& info) const;
    /// Why draws did not repeat (ProfRepeat lines).
    struct RepeatMisses {
        u64 first{}, packet{}, registers{}, images{}, ring{}, vs{}, ps{}, other{};
        std::array<u32, 0x10000> opcodes{};
        std::unordered_map<u32, u32> words;
    };
    RepeatMisses misses;
    void ReportMisses();
    /// True when only user data (vertex pointers, constants) can differ from the previous draw: program, targets
    /// and fixed state stay as they are. The flags name the stages whose bindings must be made again.
    bool Repeats(bool is_indexed, bool& bind_vs, bool& bind_ps);
    bool FilterDraw();
    void EliminateFastClear();
    void Resolve();
    void Report(const std::string& what);
    /// For string literals: cheap enough for the draw path.
    void Report(const char* literal);
    /// Once per `cause`, with the details of the first occurrence.
    void ReportFirst(const char* cause, const std::string& details);
    template <typename Sent, typename Value>
    bool UniformChanged(Sent& sent, const Value& value);
    bool BindTargets(const GraphicsProgram& program, AttachedTargets& targets);
    GLuint FramebufferFor(const AttachedTargets& targets);
    /// A buffer fill that covers a whole GPU-written color image, done as a GL clear; null if
    /// the image or value does not qualify (the caller re-uploads instead).
    Image* ClearFilledImage(VAddr address, u64 size, u32 value);
    /// Last BufferFillShader fill per address: lets a repeated fill skip the CPU write.
    struct LastFill {
        u64 bytes{};
        u32 value{};
        u64 hash{};
    };
    std::array<u32, AmdGpu::NUM_CLIP_PLANES * 4> cached_clip_planes{};
    u32 cached_clip_planes_gen{};
    u32 cached_clip_planes_offset{StreamRing::NoOffset};
    tsl::robin_map<VAddr, LastFill> last_fills;
    bool AttachImage(GLenum attachment, const Image& image);
    void ClearTargets(const AttachedTargets& targets);
    void BindStage(const Shader::Info& info, StageLocations& locations,
                   const Shader::Backend::GLSL::Stage& glsl, bool keep_buffers, bool keep_textures);
    /// Set by BindTexture: a real image was bound, not the stand-in for a missing one.
    bool texture_found{};
    u32 BindTexture(const Shader::Info& info, const Shader::Backend::GLSL::CombinedSampler& combined,
                     GLuint unit);
    GLuint SamplerFor(AmdGpu::Sampler sharp, bool shadow, bool is_depth, bool nearest_only);
    bool BindVertexInputs(const GraphicsProgram& program, u32 first_instance, u32 first_vertex,
                          bool rect_list);
    void SetEnabledAttributes(u32 wanted);
    /// Adds the draw to `batch` instead of issuing it; false when it has to be issued by itself.
    bool GatherDraw(const GraphicsProgram& program, bool is_indexed, u32 index_offset, u32 first_vertex);
    /// Issues the gathered draws. Goes before anything that changes state they depend on.
    void FlushBatch() {
        if (!batch.Empty()) {
            IssueBatch();
        }
    }
    void IssueBatch();
#ifdef __SWITCH__
    /// Whether the GPU itself is what holds the frame rate back (ProfGpu line).
    GLsync frame_fence{};
    u64 frame_sent{};
    u64 frame_seen_busy{};
    void PollFrame();

public:
    void NoteFrameSent();

private:
#endif
    bool PrepareIndexedRectangles(const GraphicsProgram& program, u32 index_offset, u32 first_vertex,
                                  u32 first_instance, GLsizei& strip_instances);
    bool WriteRectInputs(const GraphicsProgram& program, u32 first_instance, u32 guest_instances);
    bool VerticesReachable(u64 highest_vertex);
    GuestIndices GuestIndexRange(u32 index_offset);
    void BeginStreams();
    void CommitStreams();
    void ForgetStreamCopies();
    void ApplyViewportScissor(GraphicsProgram& program, bool scaled);
    void ApplyDepthStencil();
    void ApplyRasterState();
    void ApplyBlend(const GraphicsProgram& program, const AttachedTargets& targets);
    bool TryKnownCompute(const Shader::Info& info);

    AmdGpu::Liverpool* liverpool;
    Core::MemoryManager* memory;
    Capabilities capabilities;
    bool gles;
    bool separate_blend;
    bool anisotropy;
    float max_anisotropy{1.0f};
    u32 max_viewport_width;
    u32 max_viewport_height;
    GlState state;
    GuestWriteWatch* watch;
    StreamRing ring;
    std::unique_ptr<StreamRing> gles_shader_ring;
    StreamRing& shader_ring; ///< `ring` itself on desktop OpenGL
    TextureCache texture_cache;
    ShaderCache shaders;
    GLuint vertex_array{};
    GLuint black_texture{};
    GLuint resolve_framebuffers[2]{};
    u32 enabled_attributes{};
    struct CachedFramebuffer {
        GLuint handle;
        std::array<GLuint, AmdGpu::NUM_COLOR_BUFFERS + 1> textures;
    };
    std::unordered_map<u64, CachedFramebuffer> framebuffers;
    u64 last_framebuffer_key{};
    GLuint last_framebuffer{};
    bool has_last_framebuffer{};
    struct SamplerKey {
        u64 raw0;
        u64 raw1;
        bool shadow;
        bool nearest_only;
        bool operator==(const SamplerKey&) const = default;
    };
    struct SamplerKeyHash {
        size_t operator()(const SamplerKey& key) const {
            return size_t(key.raw0 ^ (key.raw1 * 31) ^ u64(key.shadow) ^ (u64(key.nearest_only) << 1));
        }
    };
    tsl::robin_map<SamplerKey, GLuint, SamplerKeyHash> samplers;
    SamplerKey last_sampler_key{};
    GLuint last_sampler{};
    bool has_last_sampler{};
    std::vector<u8> gds;
    std::vector<u32> expanded_indices;
    std::vector<std::array<u32, 4>> rect_input_table;
    u64 vertex_reach{}; ///< the last vertex every attribute of this draw can name inside the ring
    // These tables black out the picture on Direct3D 11 (ANGLE on Windows). PS4NX: on Switch (Mesa) they are used
    // for other titles than Dragon's Crown, which never draws indexed rectangle lists: Odin Sphere's notice screen does.
    static bool IndexedRectTables();
    std::unordered_set<std::string> reported;
    std::unordered_set<const char*> reported_literals;
    u64 draws{};
    u64 draws_reaching_gl{};
    std::FILE* trace_file{};
    u32 trace_draw_idx{};
    struct TraceTexEntry {
        char stage;
        u32 unit;
        VAddr addr;
        u32 w, h;
        GLenum target;
        GLuint handle;
        GLint gl_w;
        bool gpu_written;
        u32 fmt;
        u32 num_fmt;
        u8 base_mip, last_mip;
    };
    std::vector<TraceTexEntry> trace_textures;
    char trace_bind_stage{'?'};
    std::map<std::tuple<StageModule*, StageModule*, Shader::Backend::GLSL::PrimitiveExpansion>, u32> trace_programs;
};

} // namespace OpenGL
