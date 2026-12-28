// SPDX-License-Identifier: GPL-2.0-or-later
// Guest images as OpenGL textures. A write watch says whether guest memory may have changed, and
// only then is it hashed; the hash decides whether the texture is uploaded again.
#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "video_core/amdgpu/cb_db_extent.h"
#include "video_core/amdgpu/regs.h"
#include "video_core/renderer_opengl/gl_content_check.h"
#ifdef __SWITCH__
#include "video_core/renderer_opengl/gl_half_loader.h"
#endif
#include "video_core/renderer_opengl/gl_api.h"
#include "video_core/renderer_opengl/gl_format.h"
#include "video_core/renderer_opengl/gl_guest_watch.h"
#include "video_core/renderer_opengl/gl_primitives.h"
#include "video_core/texture_cache/image_info.h"

namespace Libraries::VideoOut {
struct BufferAttributeGroup;
}

namespace Shader {
struct ImageResource;
}

namespace OpenGL {

class GlState;
struct Capabilities;

/// Per-object sampling state: a texture has one, whatever view of it a draw asks for.
struct SampledView {
    std::array<GLint, 4> swizzle{GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA};
    GLint base_level{};
    GLint max_level{};
    bool operator==(const SampledView&) const = default;
};

struct Image {
    VideoCore::ImageInfo info;
    GLuint handle{};
    GLenum target{};
    const TextureFormat* format{};
    bool odin720{};
    bool is_srgb{};
    bool gpu_written{};
    bool watched{};
    u64 watch_stamp{};
    u64 content_hash{};
    u64 host_write_seen{}; ///< NoteHostWrite generation this image was last checked against
    u64 full_hash{};       ///< Switch: hash of the whole content, from the last full check
    u64 sampled_hash{};    ///< Switch: sampled hash of a volatile texture, to see a change between full hashes
    u64 full_checked_frame{};
    u8 stable_checks{};     ///< Switch: full checks in a row that found it unchanged (spaces the next ones out)
    ContentCheck check{};   ///< Switch: a part of the look a frame (Fast drawing)
    bool volatile_content{}; ///< Switch: changed where the sampled hash does not look: hashed whole from then on
    bool half_wanted{}; ///< Switch: to be kept at half resolution; whole (downscale 0) until its copy is there
    u64 half_job{};     ///< Switch: the HalfLoader job this content waits for
    u32 downscale{}; ///< Switch: a big BC7 atlas kept at half resolution (1) to save GPU memory
    u64 checked_frame = ~0ull;
    u64 last_used_frame{};
    TextureRetryBackoff retry{};
    SampledView view{};
};

GLenum ImageTarget(AmdGpu::ImageType type);

class TextureCache {
public:
    TextureCache(GlState& state, GuestWriteWatch& watch, const Capabilities& capabilities);
    ~TextureCache();

    /// Null for a format the backend does not map (logged once).
    Image* FindTexture(const AmdGpu::Image& sharp, const Shader::ImageResource& desc);
    Image* FindColorTarget(const AmdGpu::ColorBuffer& buffer, AmdGpu::CbDbExtent hint);
    Image* FindDepthTarget(const AmdGpu::DepthBuffer& buffer, u32 num_slices, VAddr htile_address,
                           AmdGpu::CbDbExtent hint);
    Image* FindDisplayBuffer(const Libraries::VideoOut::BufferAttributeGroup& group, VAddr address);
    /// An image already at this address, whatever its format.
    Image* FindAt(VAddr address, u64 size);

    /// `image` must be bound to `unit`.
    void ApplyView(Image& image, GLuint unit, const SampledView& view);

    /// Any thread: guest memory went away; the images over it die on the GPU thread.
    void QueueUnmap(VAddr address, u64 size);
    /// A write made on the GPU's behalf, in order with the draws.
    /// `cleared` already holds the new content (a GL clear): not re-uploaded.
    void NoteGpuWrite(VAddr address, u64 size, const Image* cleared = nullptr);
    /// Any thread: the runtime wrote guest memory itself (font glyphs...). Where the content is only sampled
    /// (Switch), an image over the range is uploaded at its next use whatever its hash says.
    void NoteHostWrite(VAddr address, u64 size);
    void NextFrame();

    /// Called before an image's texture is deleted (framebuffers refer to it).
    void SetDestroyCallback(std::function<void(GLuint texture)> callback) {
        on_destroy = std::move(callback);
    }

    /// While equal, the images found for a draw are still the ones to bind, checked for this frame.
    struct BindEpoch {
        u64 resolved;
        u64 host_writes;
        u64 frame;
        bool operator==(const BindEpoch&) const = default;
    };
    [[nodiscard]] BindEpoch Epoch() const {
        return {resolve_generation, host_write_generation.load(std::memory_order_acquire), frame};
    }

    void RegisterMeta(VAddr address);
    bool ClearMeta(VAddr address);
    bool IsMeta(VAddr address) const;
    bool IsMetaCleared(VAddr address) const;
    void TouchMeta(VAddr address);

private:
    /// What a guest descriptor resolved to: building an ImageInfo per bind is the expensive part.
    struct ResolvedImage {
        u64 key;
        u64 generation;
        Image* image;
    };
    static constexpr u32 ResolvedSlots = 1u << 12;

    Image* Resolved(u64 key);
    void Remember(u64 key, Image* image);
    Image* Find(const VideoCore::ImageInfo& info, GLenum target, bool is_target);
    Image* Create(const VideoCore::ImageInfo& info, GLenum target, bool is_target);
    bool Allocate(Image& image);
    void Refresh(Image& image);
    void MarkTarget(Image& image);
    void Upload(Image& image);
    void UploadLevel(Image& image, u32 level, const u8* data, u32 pitch, u32 rows);
    void Sweep(u64 max_unused_frames = ~0ull);

    GlState& state;
    GuestWriteWatch& watch;
    const Capabilities& capabilities;
    bool gles;
    std::unordered_map<VAddr, std::vector<std::unique_ptr<Image>>> images;
    std::vector<ResolvedImage> resolved;
    u64 resolve_generation{1};
    std::vector<u8> scratch;
    std::vector<u8> tight;
    std::vector<u8> converted;
    std::unordered_map<VAddr, bool> meta;
    std::unordered_set<u32> reported_formats;
    std::function<void(GLuint)> on_destroy;
    u64 frame{};
    std::mutex unmap_mutex;
    struct HostWrite {
        VAddr begin, end;
        u64 generation;
    };
    static constexpr u32 HostWriteSlots = 512;
    std::mutex host_write_mutex;
    std::array<HostWrite, HostWriteSlots> host_writes{};
    std::atomic<u64> host_write_generation{0};
    u64 piece_check_frame{~0ull}; ///< Switch: the frame piece_check_bytes counts for
    u64 piece_check_bytes{};
    u64 full_check_frame{~0ull}; ///< Switch: the frame whose one whole-content check is used
    std::atomic<u64> host_write_frame{0}; ///< the frame of the last NoteHostWrite (sceFont drew a glyph)
    u64 full_check_bytes{};
    bool HostWrittenSince(VAddr address, u64 size, u64 seen);
#ifdef __SWITCH__
    /// New storage, whole (0) or half (1), in place of the one it has; false, nothing changed, without the memory.
    bool ReplaceStorage(Image& image, u32 shrink);
    bool ShowWhole(Image& image, const u8* data, size_t stride, size_t row_bytes, u32 block_rows, u64 key, bool bc3);
    bool UploadHalfFromMemory(Image& image);
    void KeepHalf(u64 memory_key, const std::vector<u8>& halved, size_t row_bytes);
    void FinishHalfJob();
    std::unique_ptr<HalfLoader> half_loader;
    std::unique_ptr<BandPool> bands;
    HalfMemory half_memory;
    size_t half_limit{};
#endif
    std::vector<std::pair<VAddr, u64>> pending_unmaps;
};

} // namespace OpenGL

