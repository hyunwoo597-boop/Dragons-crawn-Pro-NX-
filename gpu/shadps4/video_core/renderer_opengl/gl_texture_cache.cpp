// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef __SWITCH__
#include "video_core/renderer_opengl/odin_resolution.h"
#include "video_core/renderer_opengl/odin_perf.h"
#include "../../../../launcher/game_texture.h"
#include "../../../../src/texhalf_codec.h"
#endif
#include <algorithm>
#include <atomic>
#include <thread>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <xxhash.h>
#include "dcp_settings.h"

#include "core/libraries/videoout/buffer.h"
#include "core/memory.h"
#include "shader_recompiler/resource.h"
#include "video_core/amdgpu/resource.h"
#include "video_core/renderer_opengl/gl_capabilities.h"
#include "video_core/renderer_opengl/gl_detile.h"
#include "video_core/renderer_opengl/gl_state.h"
#include "video_core/renderer_opengl/gl_texture_cache.h"
#include <cstdio>
#include <string>

#ifdef __SWITCH__
#include "video_core/renderer_opengl/gl_rasterizer.h"
extern "C" void nx_platform_trace(const char* format, ...);
extern "C" const char* nx_platform_root(void);
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "dcp_toggles.h"
#include "nx/nx_platform.h"
extern "C" void nx_large_arena_stats(uint64_t* used, uint64_t* free_bytes,
                                     uint64_t* largest_free, int* allocations, int* free_spans);
#endif

namespace OpenGL {
namespace {

#ifdef __SWITCH__
constexpr u64 UnusedFramesBeforeEviction = 300;
// 0 idle, 1 queued, 2 executing, 3 cleanup finished (textures restore on use).
std::atomic<int> manual_graphics_recovery{0};
#else
constexpr u64 UnusedFramesBeforeEviction = 1800;
#endif
constexpr u32 TileRows = 8;

enum class ResolvedKind : u64 { Texture = 1, Color = 2, Depth = 3 };

u64 ResolveKey(ResolvedKind kind, const void* descriptor, size_t size, u64 extra) {
    return XXH3_64bits_withSeed(descriptor, size, extra << 2 | u64(kind));
}

bool IsSrgbFormat(vk::Format format) {
    return vk::to_string(format).find("Srgb") != std::string::npos;
}

u64 ReadableSize(VAddr address, u64 size) {
    return Core::Memory::Instance()->ClampRangeSize(address, size);
}

/// Switch: 8- and 16-bit textures up to 4 MiB are hashed whole. The game copies the glyphs it draws with sceFont
/// (player messages, default messages) into such a texture a cell at a time, anywhere in it; sampling four windows
/// missed those writes, and the stale texture showed as scrambled or white text.
bool HashedWhole(u32 bits, u64 size) {
    return bits != 0 && bits <= 16 && size <= 4 * 1024 * 1024;
}

/// Switch: a large texture is hashed in many small windows spread over all of it. Four 4 KiB windows (start, thirds,
/// end) missed the game loading another character's pieces into the same memory: the corners and thirds of those
/// atlases are often the same transparent blocks, the old texture stayed, and parts of characters went missing.
/// 1024 windows of 32 bytes (two BC blocks): the 192 windows of 128 bytes still missed three 2048x1024 BC3 character
/// atlases replaced at once (log of ps4nx-62), and the character stayed invisible until the slow whole-content check.
/// Largest piece of a texture handed to the driver in one upload call.
constexpr size_t UploadBand = 1u << 20;

u64 SampledHash(const u8* data, u64 size, ContentCheck* parts = nullptr) {
    constexpr u64 Windows = 1024;
    constexpr u64 Window = 32;
    // The windows are gathered and hashed once: 1024 separate hash calls per texture per frame cost too much.
    alignas(16) static thread_local u8 gathered[(Windows + 1) * Window];
    const u64 span = size - Window;
    std::memcpy(gathered, data, Window);
    std::memcpy(gathered + Window, data + span, Window);
    const auto finish = [&] {
        const u64 hash = XXH3_64bits_withSeed(gathered, sizeof(gathered), size);
        if (parts) parts->TakeParts(gathered, size, hash);
        return hash;
    };
    if (OdinPerf::Active() && OdinPerf::Gather(gathered,data,size))
        return finish();
    for (u64 i = 1; i < Windows; ++i) {
        // Even spacing plus a fixed jitter, so the windows do not all land on the same column of a tiled image.
        const u64 jitter = ((i * 0x9E3779B97F4A7C15ull) >> 40) % (span / Windows + 1);
        const u64 offset = (span * i / Windows + jitter) & ~u64(15);
        std::memcpy(gathered + (i + 1) * Window, data + std::min(offset, span), Window);
    }
    return finish();
}

u64 HashTextureContent(const u8* data, u64 size, u32 bits = 0) {
#ifdef __SWITCH__
    constexpr u64 FullLimit = 32 * 1024;
    if (size <= FullLimit || HashedWhole(bits, size)) {
        return XXH3_64bits(data, size);
    }
    return SampledHash(data, size);
#else
    return HashGuestRange(data, size);
#endif
}

} // namespace

GLenum ImageTarget(AmdGpu::ImageType type) {
    switch (type) {
    case AmdGpu::ImageType::Color1D:
        return GL_TEXTURE_1D;
    case AmdGpu::ImageType::Color1DArray:
        return GL_TEXTURE_1D_ARRAY;
    case AmdGpu::ImageType::Color2DArray:
        return GL_TEXTURE_2D_ARRAY;
    case AmdGpu::ImageType::Color3D:
        return GL_TEXTURE_3D;
    default:
        return GL_TEXTURE_2D;
    }
}

TextureCache::TextureCache(GlState& state_, GuestWriteWatch& watch_, const Capabilities& capabilities_)
    : state{state_}, watch{watch_}, capabilities{capabilities_}, gles{capabilities_.gles},
      resolved(ResolvedSlots) {}

TextureCache::~TextureCache() {
    for (auto& [address, list] : images) {
        for (auto& image : list) {
            gl::DeleteTextures(1, &image->handle);
        }
    }
}

#ifdef __SWITCH__
/// PS4NX: the game's 4096-wide BC7 atlases (characters, stages) take 16 MiB of GPU memory each and ran the large-block
/// arena dry in long sessions. Kept at half resolution they take 4 MiB; the Switch shows them at 720p anyway.
/// nx.ini TEX_HALF=0 keeps them whole. Shaders see the guest size (textureSize <<, texelFetch >> by <sampler>_sh).
static bool HalvesTexture(const VideoCore::ImageInfo& info, const TextureFormat* format, GLenum target) {
    static const int enabled = [] {
        const char* v = std::getenv("DCP_TEX_HALF");
        return v && v[0] == '0' ? 0 : 1;
    }();
    if (!enabled || target != GL_TEXTURE_2D || !format || !format->compressed) return false;
    // BPTC (BC7) unorm/srgb; PS4NX: S3TC DXT5 (BC3) unorm/srgb too for other titles than Dragon's Crown (Odin Sphere's
    // 4096 atlases are BC3).
    const bool bc7 = format->internal_format == 0x8E8C || format->internal_format == 0x8E8D;
    const bool bc3 = (format->internal_format == 0x83F3 || format->internal_format == 0x8C4F) &&
                     !(OdinPerf::DcpTitle());
    if (!bc7 && !bc3) return false;
    if (std::max(info.resources.levels, 1u) != 1 || info.num_bits != 128) return false;
    if (info.size.width < 4096 && info.size.height < 4096) return false;
    return info.size.width % 8 == 0 && info.size.height % 8 == 0;
}

/// sdmc:/switch/ps4nx/<title>/cache/texhalf/<hash>.bc7, or empty when the folder cannot be made.
static std::string HalfCachePath(u64 key) {
    static const std::string folder = [] {
        const char* root = nx_platform_root();
        std::string base = root ? root : "sdmc:/switch/ps4nx";
        ::mkdir((base + "/cache").c_str(), 0777);
        base += "/cache/texhalf";
        ::mkdir(base.c_str(), 0777);
        struct stat st{};
        return ::stat(base.c_str(), &st) == 0 && S_ISDIR(st.st_mode) ? base : std::string{};
    }();
    if (folder.empty()) return {};
    char name[32];
    std::snprintf(name, sizeof name, "/%016llx.bc7", (unsigned long long)key);
    return folder + name;
}

/// Half-resolution BC7: each output block is the 2x2 average of four source blocks, re-encoded.
using dcp::texhalf::HalveBc7Rows;
using dcp::texhalf::HalfCacheKey;

/// Every output row, split over three threads.
extern "C" void nx_platform_cpu_report(void);

static void HalveBc7(const u8* data, size_t stride, u32 out_columns, u32 out_rows, u8* out, bool bc3 = false) {
    const size_t out_row_bytes = size_t(out_columns) * 16;
    const u32 third = (out_rows + 2) / 3;
    auto work = [&](u32 k) {
        if (k) nx_platform_use_core(k == 1 ? 1 : 3); // libnx starts every thread on the same core
        const u32 first = k * third;
        if (first >= out_rows) return;
        HalveBc7Rows(data + size_t(2 * first) * stride, stride, out + size_t(first) * out_row_bytes, out_columns, 0,
                     std::min(third, out_rows - first), bc3);
    };
    std::thread a(work, 1u), b(work, 2u);
    work(0u);
    a.join();
    b.join();
}

static std::string EmbeddedHalfCachePath(u64 key) {
    char name[64];
    std::snprintf(name,sizeof name,"romfs:/texhalf/%016llx.bc7",(unsigned long long)key);
    return name;
}
static bool ReadHalfCache(const std::string& path, u64 key, std::vector<u8>& out) {
    const auto read = [&](const std::string& p) {
        // read(), not fread(): fread fills its small buffer again and again, thousands of requests to the SD card for a
        // 4 MiB picture, while the frame waits.
        const int fd = p.empty() ? -1 : ::open(p.c_str(), O_RDONLY);
        if (fd < 0) return false;
        size_t done = 0;
        while (done < out.size()) {
            const ssize_t n = ::read(fd, out.data() + done, out.size() - done);
            if (n <= 0) break;
            done += size_t(n);
        }
        u8 more;
        const bool ok = done == out.size() && ::read(fd, &more, 1) == 0;
        ::close(fd);
        return ok;
    };
    return read(path) || read(EmbeddedHalfCachePath(key));
}

static void WriteHalfCache(const std::string& path, const std::vector<u8>& data) {
    if (path.empty()) return;
    static std::atomic<u32> serial{0};
    const std::string partial = path + "." + std::to_string(serial.fetch_add(1)) + ".part"; // the game and the prepare
    if (FILE* f = std::fopen(partial.c_str(), "wb")) {                                     // task may write at once
        const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
        if (std::fclose(f) == 0 && ok) {
            std::rename(partial.c_str(), path.c_str());
        } else {
            std::remove(partial.c_str());
        }
    }
}

/// Settings > Graphics > Prepare big textures: one BC7 surface from the game files, its blocks in linear order.
/// 0: not one the game halves, 1: already prepared, 2: prepared now, -1: could not be saved.
/// PS4NX: dcp_texhalf_prepare_format with bc3 = 1 for a BC3 surface (Odin Sphere).
extern "C" int dcp_texhalf_prepare_format(const u8* blocks, u32 width, u32 height, int bc3) {
    if ((width < 4096 && height < 4096) || width % 8 || height % 8) return 0;
    const u32 block_columns = width / 4, block_rows = height / 4;
    const size_t row_bytes = size_t(block_columns) * 16;
    const u64 key = HalfCacheKey(blocks, row_bytes, row_bytes, block_rows, width, height, bc3 != 0);
    const std::string path = HalfCachePath(key);
    struct stat st{};
    if ((!path.empty() && ::stat(path.c_str(), &st) == 0 && size_t(st.st_size) == row_bytes * block_rows / 4) ||
        (::stat(EmbeddedHalfCachePath(key).c_str(), &st) == 0 && size_t(st.st_size) == row_bytes * block_rows / 4)) return 1;
    if (path.empty()) return -1;
    std::vector<u8> halved(row_bytes / 2 * (block_rows / 2));
    HalveBc7(blocks, row_bytes, block_columns / 2, block_rows / 2, halved.data(), bc3 != 0);
    WriteHalfCache(path, halved);
    return ::stat(path.c_str(), &st) == 0 ? 2 : -1;
}
extern "C" int dcp_texhalf_prepare(const u8* blocks, u32 width, u32 height) {
    return dcp_texhalf_prepare_format(blocks, width, height, 0);
}
#endif

#ifdef __SWITCH__
/// What became of the big textures since the last PerfTex line.
static struct {
    u32 memory, background, made, waited, swapped;
    u64 ticks, worst;
} half_stats;

/// The guest's bytes and how they are read; 0 when they were not hashed.
static u64 HalfMemoryKey(const Image& image) {
    if (image.full_hash == 0) return 0;
    const auto& info = image.info;
    const u64 parts[] = {image.full_hash, u64(info.size.width) << 32 | info.size.height, u64(image.format->internal_format),
                         u64(info.mips_layout[0].pitch) << 32 | u64(info.tile_mode), u64(info.array_mode),
                         u64(info.alt_tile) << 32 | u64(info.bank_swizzle)};
    const u64 key = XXH3_64bits(parts, sizeof parts);
    return key ? key : 1;
}

static bool IsBc3(const TextureFormat* format) {
    return format->internal_format == 0x83F3 || format->internal_format == 0x8C4F;
}

bool TextureCache::ReplaceStorage(Image& image, u32 shrink) {
    const auto& size = image.info.size;
    const GLuint old = image.handle;
    const GLsizei width = GLsizei(size.width >> shrink), height = GLsizei(size.height >> shrink);
    while (gl::GetError() != 0) {}
    GLuint fresh = 0;
    gl::GenTextures(1, &fresh);
    state.BindForEdit(GL_TEXTURE_2D, fresh);
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    if (gles) {
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    gl::CompressedTexImage2D(GL_TEXTURE_2D, 0, image.format->internal_format, width, height, 0,
                             ((width + 3) / 4) * ((height + 3) / 4) * GLsizei(image.info.num_bits / 8), nullptr);
    if (gl::GetError() != GL_NO_ERROR) {
        gl::DeleteTextures(1, &fresh);
        state.ForgetTextures();
        if (old) state.BindForEdit(GL_TEXTURE_2D, old);
        return false;
    }
    if (old) {
        if (on_destroy) on_destroy(old);
        gl::DeleteTextures(1, &old);
    }
    image.handle = fresh;
    image.view = SampledView{};
    image.downscale = shrink;
    ++resolve_generation;
    state.ForgetTextures();
    state.BindForEdit(GL_TEXTURE_2D, fresh);
    return true;
}

/// The whole atlas is shown for now and its half-size copy is read, or made, meanwhile. False: wait for it as before,
/// there is no memory to spare or enough of them are on their way.
bool TextureCache::ShowWhole(Image& image, const u8* data, size_t stride, size_t row_bytes, u32 block_rows, u64 key, bool bc3) {
    static const bool enabled = [] {
        const char* v = std::getenv("DCP_TEX_BACKGROUND");
        return !(v && v[0] == '0');
    }();
    const size_t whole = row_bytes * block_rows;
    if (!enabled || whole > (16ull << 20) || (half_loader && half_loader->Unfinished() >= 3)) return false;
    uint64_t used = 0, free_bytes = 0, largest = 0;
    nx_large_arena_stats(&used, &free_bytes, &largest, nullptr, nullptr);
    if (free_bytes < (72ull << 20) || largest < (40ull << 20)) return false;
    struct stat st{};
    const std::string path = HalfCachePath(key);
    const bool on_card = (!path.empty() && ::stat(path.c_str(), &st) == 0 && size_t(st.st_size) == whole / 4) ||
                         (::stat(EmbeddedHalfCachePath(key).c_str(), &st) == 0 && size_t(st.st_size) == whole / 4);
    if (!on_card && (free_bytes < (112ull << 20) || largest < (72ull << 20))) return false;
    if (image.downscale != 0 && !ReplaceStorage(image, 0)) return false;
    HalfJob job;
    job.address = image.info.guest_address;
    job.memory_key = HalfMemoryKey(image);
    job.key = key;
    job.out_columns = u32(row_bytes / 32);
    job.out_rows = block_rows / 2;
    job.bc3 = bc3;
    if (!on_card) {
        job.source.resize(whole);
        for (u32 row = 0; row < block_rows; ++row) std::memcpy(job.source.data() + row * row_bytes, data + row * stride, row_bytes);
    }
    if (!half_loader) {
        half_loader = std::make_unique<HalfLoader>(
            [](HalfJob& j) {
                j.out.resize(size_t(j.out_columns) * 16 * j.out_rows);
                const std::string file = HalfCachePath(j.key);
                j.ok = ReadHalfCache(file, j.key, j.out);
                if (!j.ok && !j.source.empty()) {
                    HalveBc7Rows(j.source.data(), size_t(j.out_columns) * 32, j.out.data(), j.out_columns, 0, j.out_rows, j.bc3);
                    WriteHalfCache(file, j.out);
                    j.ok = true;
                }
            },
            [] { nx_platform_use_core(3); });
    }
    ++(on_card ? half_stats.background : half_stats.made);
    image.half_job = half_loader->Submit(std::move(job));
    return true;
}

static void UploadHalfRows(const TextureFormat* format, u32 out_columns, u32 first_row, u32 rows, const u8* data) {
    gl::CompressedTexSubImage2D(GL_TEXTURE_2D, 0, 0, GLint(first_row * 4), GLsizei(out_columns * 4), GLsizei(rows * 4),
                                format->internal_format, GLsizei(size_t(out_columns) * 16 * rows), data);
}

/// This content's copy is still in memory: no untiling, no SD card.
bool TextureCache::UploadHalfFromMemory(Image& image) {
    const PiecedBytes* copy = half_memory.Find(HalfMemoryKey(image));
    if (!copy) return false;
    const u32 out_columns = image.info.size.width / 8, out_rows = image.info.size.height / 8;
    const size_t row_bytes = size_t(out_columns) * 16;
    if (copy->Size() != row_bytes * out_rows) return false;
    if (image.downscale == 0 && !ReplaceStorage(image, 1)) return false;
    image.half_job = 0;
    state.BindForEdit(GL_TEXTURE_2D, image.handle);
    u32 row = 0;
    for (size_t i = 0; i < copy->Count(); ++i) {
        const u32 rows = u32(copy->Length(i) / row_bytes);
        UploadHalfRows(image.format, out_columns, row, rows, copy->Data(i));
        row += rows;
    }
    ++half_stats.memory;
    return true;
}

void TextureCache::KeepHalf(u64 memory_key, const std::vector<u8>& halved, size_t row_bytes) {
    // Whole rows in each piece, so a piece can be uploaded as it is.
    if (memory_key == 0 || row_bytes == 0 || PiecedBytes::Piece % row_bytes != 0) return;
    half_memory.Put(memory_key, halved.data(), halved.size(), half_limit);
}

/// Once a frame, between frames: a copy that is there takes the whole atlas's place.
void TextureCache::FinishHalfJob() {
    if ((frame & 63) == 1) {
        uint64_t total = 0, free_bytes = 0;
        nx_platform_heap_info(&total, &free_bytes);
        // What is kept counts as free: it can go at any time.
        const u64 spare = free_bytes + half_memory.Bytes();
        half_limit = spare > (256ull << 20) ? 64ull << 20 : spare > (192ull << 20) ? 32ull << 20 : 0;
        half_memory.Trim(half_limit);
    }
    HalfJob job;
    if (!half_loader || !half_loader->Take(job)) return;
    const auto list = images.find(VAddr(job.address));
    if (list == images.end()) {
        if (job.ok) KeepHalf(job.memory_key, job.out, size_t(job.out_columns) * 16);
        return;
    }
    if (job.ok) KeepHalf(job.memory_key, job.out, size_t(job.out_columns) * 16);
    for (auto& image : list->second) {
        if (image->half_job != job.id) continue;
        image->half_job = 0;
        if (!job.ok || image->gpu_written || image->handle == 0 || image->downscale != 0) return;
        if (!ReplaceStorage(*image, 1)) return;
        const size_t row_bytes = size_t(job.out_columns) * 16;
        const u32 band = std::max<u32>(u32(UploadBand / row_bytes), 4u);
        for (u32 row = 0; row < job.out_rows; row += band)
            UploadHalfRows(image->format, job.out_columns, row, std::min(band, job.out_rows - row), job.out.data() + row * row_bytes);
        ++half_stats.swapped;
        return;
    }
}
#endif

bool TextureCache::Allocate(Image& image) {
    const auto& info = image.info;
    const auto* format = image.format;
    const u32 levels = std::max(info.resources.levels, 1u);
#ifdef __SWITCH__
    image.downscale = HalvesTexture(info, format, image.target) ? 1 : 0;
    image.half_wanted = image.downscale != 0;
    image.half_job = 0;
#endif
    const u32 shrink = image.downscale;
    const u32 layers = image.target == GL_TEXTURE_3D ? info.size.depth : info.resources.layers;
    const auto create_object = [&] {
        gl::GenTextures(1, &image.handle);
        state.BindForEdit(image.target, image.handle);
        gl::TexParameteri(image.target, GL_TEXTURE_BASE_LEVEL, 0);
        gl::TexParameteri(image.target, GL_TEXTURE_MAX_LEVEL, GLint(levels - 1));
        image.view.max_level = GLint(levels - 1);
        if (gles) {
            // A fetch has no sampler: OpenGL ES calls integer and depth images incomplete under the defaults.
            gl::TexParameteri(image.target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl::TexParameteri(image.target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        }
    };
    auto alloc_levels = [&] {
        state.BindForEdit(image.target, image.handle);
        for (u32 level = 0; level < levels; ++level) {
            const GLsizei width = image.odin720 ? 1280 : GLsizei(std::max(info.size.width >> (level + shrink), 1u));
            const GLsizei height = image.odin720 ? 720 : GLsizei(std::max(info.size.height >> (level + shrink), 1u));
            const GLsizei depth = image.target == GL_TEXTURE_3D
                                      ? GLsizei(std::max(info.size.depth >> level, 1u))
                                      : GLsizei(layers);
            if (format->compressed) {
                const GLsizei blocks = ((width + 3) / 4) * ((height + 3) / 4);
                const GLsizei bytes = blocks * GLsizei(info.num_bits / 8);
                if (image.target == GL_TEXTURE_2D) {
                    gl::CompressedTexImage2D(GL_TEXTURE_2D, GLint(level), format->internal_format,
                                             width, height, 0, bytes, nullptr);
                } else {
                    gl::CompressedTexImage3D(image.target, GLint(level), format->internal_format, width,
                                             height, depth, 0, bytes * depth, nullptr);
                }
                continue;
            }
            const GLint internal = GLint(format->internal_format);
            switch (image.target) {
            case GL_TEXTURE_1D:
                gl::TexImage1D(GL_TEXTURE_1D, GLint(level), internal, width, 0, format->format,
                               format->type, nullptr);
                break;
            case GL_TEXTURE_1D_ARRAY:
                gl::TexImage2D(GL_TEXTURE_1D_ARRAY, GLint(level), internal, width, depth, 0,
                               format->format, format->type, nullptr);
                break;
            case GL_TEXTURE_2D:
                gl::TexImage2D(GL_TEXTURE_2D, GLint(level), internal, width, height, 0, format->format,
                               format->type, nullptr);
                break;
            default:
                gl::TexImage3D(image.target, GLint(level), internal, width, height, depth, 0,
                               format->format, format->type, nullptr);
                break;
            }
        }
    };
#ifdef __SWITCH__
    // A failed compressed allocation can leave several MiB attached to the texture object. Retrying
    // TexImage on that same object kept the partial storage alive and fragmented the large arena.
    // Delete it, finish the release, evict images unused this frame, then allocate a fresh name.
    const auto discard_failed = [&] {
        if (image.handle != 0) {
            gl::DeleteTextures(1, &image.handle);
            image.handle = 0;
            state.ForgetTextures();
        }
        gl::Finish();
    };
    const auto allocate_once = [&] {
        while (gl::GetError() != 0) {}
        create_object();
        alloc_levels();
        const GLenum error = gl::GetError();
        if (error != GL_NO_ERROR) {
            discard_failed();
        }
        return error;
    };

    GLenum err = allocate_once();
    bool retried = false;
    if (err == GL_OUT_OF_MEMORY) {
        retried = true;
        // None of these CPU staging buffers is in use during storage allocation.
        std::vector<u8>().swap(scratch);
        std::vector<u8>().swap(tight);
        std::vector<u8>().swap(converted);
        Sweep(0);
        gl::Finish();
        err = allocate_once();
    }
    if (err != GL_NO_ERROR) {
        image.retry.Failed(frame);
        static u32 alloc_err_logged = 0;
        if (alloc_err_logged < 32) {
            ++alloc_err_logged;
            nx_platform_trace("GL_ALLOC_ERR%s: err=0x%x addr=%#llx tgt=0x%x fmt=%s(0x%x) %ux%ux%u mips=%u comp=%d; texture deleted, retry delayed\n",
                              retried ? "(after fresh retry)" : "", err,
                              static_cast<unsigned long long>(info.guest_address), image.target,
                              vk::to_string(info.pixel_format).c_str(), format->internal_format,
                              info.size.width, info.size.height, layers, levels,
                              format->compressed ? 1 : 0);
        }
        return false;
    }
    image.retry.Succeeded();
    return true;
#else
    create_object();
    alloc_levels();
    return true;
#endif
}

Image* TextureCache::Create(const VideoCore::ImageInfo& info, GLenum target, bool is_target) {
    const auto* format = FindTextureFormat(info.pixel_format, gles);
    // ANGLE's Direct3D backends refuse a block compressed base level that is not whole blocks.
    const bool unusable = gles && format &&
                          (!FormatAvailable(*format, capabilities) ||
                           (format->compressed && (info.size.width % 4 != 0 || info.size.height % 4 != 0)));
    if (!format || unusable) {
        if (reported_formats.insert(u32(info.pixel_format)).second) {
            std::printf("OpenGL: unsupported image format %s at %#llx; its draws use a black "
                        "texture\n",
                        vk::to_string(info.pixel_format).c_str(),
                        static_cast<unsigned long long>(info.guest_address));
        }
        return nullptr;
    }
    auto image = std::make_unique<Image>();
    image->info = info;
    image->target = target;
    image->format = format;
    image->odin720 = OdinResolution::enabled && is_target && target == GL_TEXTURE_2D &&
        OdinResolution::FullSize(info.size.width, info.size.height) && !format->compressed &&
        info.resources.levels <= 1 && info.resources.layers <= 1;
#ifdef __SWITCH__
    if (image->odin720) {
        static unsigned reports = 0;
        if (reports++ < 12) nx_platform_trace("Odin: %s target %ux%u -> 1280x720\n",
            info.props.is_depth ? "depth" : "color", info.size.width, info.size.height);
    }
#endif
    image->is_srgb = IsSrgbFormat(info.pixel_format);
    Allocate(*image);
    image->last_used_frame = frame;
    auto& list = images[info.guest_address];
    list.push_back(std::move(image));
    ++resolve_generation;
    return list.back().get();
}

Image* TextureCache::Resolved(u64 key) {
    const ResolvedImage& slot = resolved[key & (ResolvedSlots - 1)];
    const bool hit = slot.key == key && slot.generation == resolve_generation;
    return hit ? slot.image : nullptr;
}

void TextureCache::Remember(u64 key, Image* image) {
    resolved[key & (ResolvedSlots - 1)] = {key, resolve_generation, image};
}

#ifdef __SWITCH__
// The font atlas may be allocated at a different tiling alignment on another
// console/run. Equal dimensions alone do not imply the same sampled layout.
static bool GlyphAtlasLayout(const VideoCore::ImageInfo& info) {
    return !info.props.is_depth && info.props.is_tiled &&
           info.size.width == 2048 && info.size.height == 2048 && info.num_bits == 32 &&
           u32(info.tile_mode) == 14 && info.resources.levels == 1 && info.resources.layers == 1 &&
           !info.props.is_volume;
}
#endif

Image* TextureCache::Find(const VideoCore::ImageInfo& info, GLenum target, bool is_target) {
    const auto it = images.find(info.guest_address);
    if (it != images.end()) {
        Image* exact = nullptr;
        for (auto& candidate : it->second) {
            const auto& known = candidate->info;
            // A texture view may have been sampled before its first use as a target.
            if (OdinResolution::enabled && is_target && !candidate->odin720 &&
                OdinResolution::FullSize(info.size.width, info.size.height) &&
                info.resources.levels <= 1 && info.resources.layers <= 1 && !candidate->format->compressed)
                continue;
            if (known.size.width != info.size.width || candidate->target != target ||
                (is_target && known.props.is_depth != info.props.is_depth)) {
                continue;
            }
            if (known.size.height == info.size.height &&
                known.pixel_format == info.pixel_format &&
                known.resources.levels == info.resources.levels) {
                if (candidate->gpu_written) {
                    return candidate.get();
                }
#ifdef __SWITCH__
                if ((GlyphAtlasLayout(info) || GlyphAtlasLayout(known)) &&
                    (known.pitch != info.pitch || known.guest_size != info.guest_size ||
                     known.tile_mode != info.tile_mode || known.array_mode != info.array_mode ||
                     known.alt_tile != info.alt_tile || known.bank_swizzle != info.bank_swizzle ||
                     known.num_samples != info.num_samples ||
                     known.resources.layers != info.resources.layers ||
                     known.mips_layout[0].offset != info.mips_layout[0].offset ||
                     known.mips_layout[0].size != info.mips_layout[0].size ||
                     known.mips_layout[0].pitch != info.mips_layout[0].pitch ||
                     known.mips_layout[0].height != info.mips_layout[0].height)) {
                    continue;
                }
#endif
                exact = candidate.get();
                continue;
            }
            // A target's height can be the tile-aligned one while its texture view has the real.
            const u32 height_gap = std::max(known.size.height, info.size.height) -
                                   std::min(known.size.height, info.size.height);
            const bool depth_view = known.props.is_depth && info.props.is_depth;
            if (candidate->gpu_written && height_gap <= TileRows &&
                (known.num_bits == info.num_bits || depth_view)) {
                return candidate.get();
            }
        }
        if (exact) {
            return exact;
        }
    }
    return Create(info, target, is_target);
}

void TextureCache::NoteHostWrite(VAddr address, u64 size) {
    if (size == 0) {
        return;
    }
    host_write_frame.store(frame ? frame : 1, std::memory_order_relaxed);
    std::scoped_lock lock{host_write_mutex};
    const u64 generation = host_write_generation.load(std::memory_order_relaxed) + 1;
    host_writes[generation % HostWriteSlots] = {address, address + size, generation};
    host_write_generation.store(generation, std::memory_order_release);
}

bool TextureCache::HostWrittenSince(VAddr address, u64 size, u64 seen) {
    std::scoped_lock lock{host_write_mutex};
    const u64 now = host_write_generation.load(std::memory_order_relaxed);
    if (now - seen >= HostWriteSlots) {
        return true; // older writes were overwritten in the ring: assume one of them hit
    }
    const VAddr end = address + size;
    for (u64 generation = seen + 1; generation <= now; ++generation) {
        const HostWrite& write = host_writes[generation % HostWriteSlots];
        if (write.generation == generation && write.begin < end && address < write.end) {
            return true;
        }
    }
    return false;
}

#ifdef __SWITCH__
static u64 MisalignedMacroShift(const VideoCore::ImageInfo& info, u32 level);

static bool IsGlyphAtlas(const Image& image) {
    return !image.gpu_written && GlyphAtlasLayout(image.info);
}

// Guest memory holds the image again: the next Refresh hashes and uploads it whole.
static void ReleaseGpuCopy(Image& image) {
    image.gpu_written = false;
    image.content_hash = 0;
    image.full_hash = 0;
    image.sampled_hash = 0;
    image.full_checked_frame = 0;
    image.checked_frame = ~0ull;
    image.watched = false;
    image.stable_checks = 0;
}
#endif

void TextureCache::Refresh(Image& image) {
    image.last_used_frame = frame;
#ifdef __SWITCH__
    if (!image.retry.CanTry(frame)) {
        return;
    }
    // Allocation OOM leaves no usable storage. Recreate the GL object itself after the
    // backoff; merely retrying TexSubImage against handle 0 can never restore the atlas.
    if (image.handle == 0) {
        if (!Allocate(image)) {
            return;
        }
        image.content_hash = 0;
    }
    // The game's font texture can be one the GPU wrote before (a clear, or an earlier target at the same address).
    // Glyphs reach it from sceFont on the host afterwards; keeping the GPU copy then showed old glyph cells, letters
    // chopped into pieces, and graphics memory recovery skipped it. Guest memory is the font texture again.
    if (image.gpu_written && GlyphAtlasLayout(image.info) && image.checked_frame != frame) {
        const u64 generation = host_write_generation.load(std::memory_order_acquire);
        bool changed = generation != image.host_write_seen &&
            HostWrittenSince(image.info.guest_address, image.info.guest_size, image.host_write_seen);
        // The game copies sceFont's glyphs into it itself, a cell at a time: while text is being drawn, compare the
        // whole of it with what it held when the GPU wrote it.
        const u64 last_glyph = host_write_frame.load(std::memory_order_relaxed);
        if (!changed && last_glyph && frame - last_glyph <= 8) {
            const u64 readable = ReadableSize(image.info.guest_address, image.info.guest_size);
            if (readable == image.info.guest_size) {
                const u64 full = XXH3_64bits(reinterpret_cast<const u8*>(image.info.guest_address), readable);
                changed = image.full_hash != 0 && full != image.full_hash;
                image.full_hash = full;
            }
        }
        if (changed) {
            static u32 logged = 0;
            if (logged++ < 16)
                nx_platform_trace("GlyphAtlas: new glyphs in a GPU-written font texture %#llx; using guest memory\n",
                                  (unsigned long long)image.info.guest_address);
            ReleaseGpuCopy(image);
            ++resolve_generation;
        }
    }
#endif
    const auto& info = image.info;
    // Depth storage is created above and never uploaded from guest memory.
    // Skip the mapping lookup and write-watch setup for these attachments.
    if (OdinPerf::Active() && info.props.is_depth) {
        image.checked_frame = frame;
        return;
    }
    VAddr source = info.guest_address;
    u64 length = info.guest_size;
    bool recheck = false;
#ifdef __SWITCH__
    const bool atlas = IsGlyphAtlas(image);
    const bool small_glyph_candidate = !image.gpu_written && !info.props.is_depth &&
        !info.props.is_block && HashedWhole(info.num_bits, info.guest_size);
    const u64 generation_at_bind = host_write_generation.load(std::memory_order_acquire);
    recheck = (atlas || small_glyph_candidate) && generation_at_bind != image.host_write_seen;
#endif
    if (image.checked_frame == frame && !recheck) {
        return;
    }
#ifdef __SWITCH__
    const bool looked_last_frame = image.checked_frame + 1 == frame;
#endif
    image.checked_frame = frame;
#ifdef __SWITCH__
    if (atlas) {
        // Match the exact range detiled in Upload, including the shifted last 16 KiB.
        source += info.mips_layout[0].offset + MisalignedMacroShift(info, 0);
        length = info.mips_layout[0].size;
    }
#endif
    const u64 size = ReadableSize(source, length);
#ifdef __SWITCH__
    // A shifted font atlas can temporarily extend beyond the mapped guest range.
    // Detiling an incomplete atlas leaves cells unwritten; do not replace the
    // last good texture or mark those incomplete bytes as the current content.
    if (atlas && size < length) {
        static u32 partial_atlas_logs = 0;
        if (partial_atlas_logs++ < 32)
            nx_platform_trace("GlyphAtlas: incomplete source base=%#llx source=%#llx readable=%llu required=%llu frame=%llu\n",
                (unsigned long long)info.guest_address, (unsigned long long)source,
                (unsigned long long)size, (unsigned long long)length, (unsigned long long)frame);
        image.content_hash = 0;
        image.full_checked_frame = 0;
        image.watched = false;
        return;
    }
#endif
    if (size == 0) {
        return;
    }
    // A partly mapped image could gain pages the watch never saw: those stay hashed each frame.
    const bool watchable =
#ifdef __SWITCH__
                           !atlas && !small_glyph_candidate &&
#endif
                           size == info.guest_size &&
                           info.guest_address + size <= GuestWriteWatch::AddressLimit;
    // A host-side write may bypass the guest write watch. Do not return
    // before consuming its generation; the later overlap check decides whether
    // this texture actually needs an upload.
    if (watchable && image.watched &&
        host_write_generation.load(std::memory_order_acquire) == image.host_write_seen &&
        image.content_hash != 0 &&
        !watch.WrittenSince(info.guest_address, size, image.watch_stamp)) {
        return;
    }
    image.watched = false;
    if (watchable) {
        if (const auto stamp = watch.TryArm(info.guest_address, size)) {
            image.watch_stamp = *stamp;
            image.watched = true;
        }
    }
    const auto* guest = reinterpret_cast<const u8*>(source);
    if (info.props.is_depth) {
        // Depth targets are never uploaded from guest memory, so skip expensive hashing.
        return;
    }
    bool host_written = false;
    if (const u64 generation = host_write_generation.load(std::memory_order_acquire);
        generation != image.host_write_seen) {
        host_written = HostWrittenSince(source, size, image.host_write_seen);
        image.host_write_seen = generation;
#ifdef __SWITCH__
        static u32 logged = 0;
        if (host_written && logged < 40) {
            ++logged;
            nx_platform_trace("HostWrite: image %#llx size %u %ux%u pitch %u bits %u tile %u fmt %d levels %u gpu_written %d%s\n",
                              (unsigned long long)info.guest_address, info.guest_size, info.size.width,
                              info.size.height, info.pitch, info.num_bits, u32(info.tile_mode),
                              int(info.pixel_format), info.resources.levels, image.gpu_written ? 1 : 0,
                              image.gpu_written ? " (kept: the GPU drew it)" : "");
        }
#endif
        // An image the GPU drew holds its content on the GPU: uploading guest memory over it would wipe it.
        host_written = host_written && !image.gpu_written;
    }
#ifdef __SWITCH__
    const u64 t0 = NxTick();
    // A texture once caught changing where the four sampled windows do not look is hashed whole every time.
    constexpr u64 VolatileLimit = 32ull << 20;
    // Glyphs reach the game's glyph texture in the frames after sceFont draws them: only then is a volatile texture
    // hashed whole (16 MiB every frame would cost several milliseconds), and the search for it runs faster.
    const u64 last_glyph = host_write_frame.load(std::memory_order_relaxed);
    const bool glyphs_recent = last_glyph && frame - last_glyph <= 8;
    // Between those frames its sampled hash still runs: a whole new picture loaded over it (another character's
    // pieces) is seen at once instead of waiting for the next glyph.
    u64 hash;
    bool hashed_whole_now = false;
#ifdef __SWITCH__
    // Glyph textures (the font atlas, the small text textures) stay outside the write watch. The glyph cells are not
    // guaranteed to intersect sampled windows, so they are hashed whole while sceFont is drawing (and 8 frames after),
    // when a host write reached them, when the sampled hash moved, and as a safety net once every 30 frames. Hashing
    // the 16 MiB atlas whole on every frame cost the GPU thread several milliseconds a frame.
    constexpr u64 GlyphSafetyFrames = 30;
    const bool glyph_texture = atlas || small_glyph_candidate;
    bool glyph_whole = true;
    if (glyph_texture && !glyphs_recent && !host_written && image.content_hash != 0 &&
        image.full_checked_frame != 0 && frame - image.full_checked_frame < GlyphSafetyFrames) {
        const u64 sampled = SampledHash(guest, size);
        glyph_whole = sampled != image.sampled_hash;
        image.sampled_hash = sampled;
    } else if (glyph_texture) {
        image.sampled_hash = SampledHash(guest, size);
    }
    if (glyph_texture && !glyph_whole) {
        hash = image.content_hash;
    } else
#endif
    if (atlas) {
        image.full_hash = XXH3_64bits(guest, size);
        image.full_checked_frame = frame ? frame : 1;
        hash = image.full_hash;
    } else if (image.volatile_content && size <= VolatileLimit) {
        const u64 sampled = SampledHash(guest, size);
        const bool sampled_changed = sampled != image.sampled_hash;
        image.sampled_hash = sampled;
        hashed_whole_now = glyphs_recent || host_written || sampled_changed;
#ifdef __SWITCH__
        hashed_whole_now = hashed_whole_now || glyph_texture; // a glyph texture gets here only when due a whole check
#endif
        hash = hashed_whole_now ? XXH3_64bits(guest, size) : image.content_hash;
        if (hashed_whole_now) {
            image.full_hash = hash;
            image.full_checked_frame = frame ? frame : 1;
        }
    } else if (OdinPerf::Active() && size > 32 * 1024 && !HashedWhole(info.num_bits, size)) {
        // On screen in the last frame too: a quarter of the windows, another one each frame. Back after a pause, or while
        // the game draws letters: all of them, as before.
        const bool part = looked_last_frame && !glyphs_recent && !host_written && image.check.has_parts &&
                          image.content_hash != 0 && image.check.sampled == image.content_hash &&
                          image.check.PartUnchanged(guest, size, frame);
        hash = part ? image.content_hash : SampledHash(guest, size, &image.check);
    } else {
        hash = HashTextureContent(guest, size, info.num_bits);
        if (small_glyph_candidate) image.full_checked_frame = frame ? frame : 1; // HashedWhole: this was a whole check
    }
    // The game copies the glyphs sceFont draws into its glyph texture a cell at a time, anywhere in it. Each frame
    // a few megabytes of the textures in use are hashed whole, in turn: a texture that changed without its sampled
    // hash changing is uploaded and becomes volatile. Volatile textures stay in this rotation too: once volatile, a
    // texture was hashed whole only when its sampled windows changed, so another character's atlas loaded over it
    // (same transparent blocks under the windows) kept the old picture for good, and that character vanished in town
    // after leaving a shop while its weapon (another texture) still showed.
    if (!atlas && !hashed_whole_now && !image.gpu_written && size > 32 * 1024 && size <= VolatileLimit &&
        !HashedWhole(info.num_bits, size)) {
        if (full_check_frame != frame) {
            full_check_frame = frame;
            full_check_bytes = 0;
        }
        const u64 budget = glyphs_recent ? 32ull << 20 : 8ull << 20;
        // Unchanged for a while: a piece at a time instead of a whole atlas in one frame. A piece that differs brings the
        // whole look at once.
        const bool in_pieces = OdinPerf::Active() && !glyphs_recent && image.stable_checks >= 3 && !image.check.pieces.empty();
        bool piece_differs = false;
        if (in_pieces) {
            if (piece_check_frame != frame) {
                piece_check_frame = frame;
                piece_check_bytes = 0;
            }
            if (piece_check_bytes < (3ull << 19) && image.check.PieceDue(frame)) {
                piece_check_bytes += ContentCheck::Piece;
                piece_differs = !image.check.NextPieceUnchanged(guest, size, frame);
            }
        }
        // PS4NX: a texture whose whole content stayed the same is checked less and less often (8, 16, 32 then
        // every 64 frames): the game's art never changes, and the sampled hash above still sees a new picture at once.
        const u64 spacing = glyphs_recent ? 1 : 8ull << std::min<u32>(image.stable_checks, 3);
        if (piece_differs || (!in_pieces && full_check_bytes < budget && frame - image.full_checked_frame >= spacing)) {
            full_check_bytes += size;
            // The pieces before the whole: a change between the two is seen in the whole, a later one in the pieces.
            if (OdinPerf::Active() && !glyphs_recent && image.stable_checks >= 2) image.check.TakePieces(guest, size, frame);
            const u64 full = XXH3_64bits(guest, size);
            if (image.full_checked_frame && full == image.full_hash) {
                if (image.stable_checks < 3) ++image.stable_checks;
            } else {
                image.stable_checks = 0;
                image.check.pieces.clear();
            }
            if (image.full_checked_frame && full != image.full_hash && hash == image.content_hash) {
                const bool was_volatile = image.volatile_content;
                image.volatile_content = true;
                image.sampled_hash = SampledHash(guest, size);
                hash = full;
                static u32 logged = 0;
                if (!was_volatile && logged < 24) {
                    ++logged;
                    nx_platform_trace("Texture: %ux%u %u-bit fmt %d at %#llx (%u bytes, tile %u) changed outside the "
                                      "sampled windows: hashed whole from now on\n",
                                      info.size.width, info.size.height, info.num_bits, int(info.pixel_format),
                                      (unsigned long long)info.guest_address, info.guest_size, u32(info.tile_mode));
                }
            }
            image.full_hash = full;
            image.full_checked_frame = frame ? frame : 1;
        }
    }
    g_nx_prof.refresh.fetch_add(NxTick() - t0, std::memory_order_relaxed);
    if (HashedWhole(info.num_bits, size) && size > 32 * 1024 && hash != image.content_hash && image.content_hash) {
        static u32 logged = 0;
        if (logged < 24) {
            ++logged;
            nx_platform_trace("Texture: %ux%u %u-bit at %#llx (%u bytes, tile %u) changed in place: uploaded again\n",
                              info.size.width, info.size.height, info.num_bits,
                              (unsigned long long)info.guest_address, info.guest_size, u32(info.tile_mode));
        }
    }
#else
    const u64 hash = image.gpu_written ? HashGuestRange(guest, size) : XXH3_64bits(guest, size);
#endif
    // On Switch only parts of a large texture are hashed: a glyph drawn into the middle of the game's font
    // texture left the hash alone, and the old texture showed as scrambled letters.
    if (hash == image.content_hash && !host_written && image.content_hash != 0) {
        return;
    }
    image.content_hash = hash;
#ifdef __SWITCH__
    image.stable_checks = 0; // changed: full checks come often again
    image.check.pieces.clear();
#endif
    while (gl::GetError() != GL_NO_ERROR) {
    }
    Upload(image);
#ifdef __SWITCH__
    // Out of memory: the texture kept nothing of this picture. Forget the hash so the content
    // is retried, but back off instead of uploading a 16 MiB atlas on every frame.
    bool upload_failed = false;
    for (GLenum error = gl::GetError(); error != GL_NO_ERROR; error = gl::GetError()) {
        // Other GL errors can also leave a glyph upload incomplete. Never
        // cache its hash as successful just because the failure was not OOM.
        if (error != GL_OUT_OF_MEMORY && !atlas) {
            continue;
        }
        upload_failed = true;
        image.content_hash = 0;
        static u32 logged = 0;
        if (logged < 24) {
            ++logged;
            nx_platform_trace("Texture: %ux%u %u-bit at %#llx (%u bytes): upload failed (GL %#x), retry delayed\n",
                              info.size.width, info.size.height, info.num_bits,
                              (unsigned long long)info.guest_address, info.guest_size, unsigned(error));
        }
    }
    if (upload_failed) {
        image.watched = false;
        image.volatile_content = false;
        image.full_checked_frame = 0;
        image.retry.Failed(frame);
    } else {
        image.retry.Succeeded();
    }
#endif
    if (image.gpu_written) {
        ++resolve_generation;
    }
    image.gpu_written = false;
}

// From here on the texture, not guest memory, holds the image; only a write the guest makes
// over it afterwards brings guest memory back (Refresh).
void TextureCache::MarkTarget(Image& image) {
    if (image.gpu_written) {
        return;
    }
    image.gpu_written = true;
    ++resolve_generation;
    const auto& info = image.info;
    if (info.props.is_depth) {
        image.content_hash = 0;
        return;
    }
    const u64 size = ReadableSize(info.guest_address, info.guest_size);
    image.content_hash =
        size ? HashTextureContent(reinterpret_cast<const u8*>(info.guest_address), size, info.num_bits) : 0;
#ifdef __SWITCH__
    // What a font-texture-shaped target held when the GPU took it over (Refresh compares against it).
    image.full_hash = size == info.guest_size && GlyphAtlasLayout(info)
        ? XXH3_64bits(reinterpret_cast<const u8*>(info.guest_address), size) : 0;
#endif
}

// Refresh would see this only at the next frame's first use, or not at all when the bytes match
// last time's, and would then replace whatever was rendered after the write.
void TextureCache::NoteGpuWrite(VAddr address, u64 size, const Image* cleared) {
    const VAddr end = address + size;
    for (auto& [base, list] : images) {
        for (auto& image : list) {
            const auto& info = image->info;
            const VAddr image_end = info.guest_address + info.guest_size;
            if (info.guest_address >= end || image_end <= address) {
                continue;
            }
            if (!image->gpu_written) {
                image->checked_frame = ~0ull;
                image->content_hash = 0;
                image->watched = false;
                continue;
            }
            if (address <= info.guest_address && end >= image_end && !info.props.is_depth &&
                image.get() != cleared) {
                Upload(*image);
            }
            const u64 readable = ReadableSize(info.guest_address, info.guest_size);
            image->content_hash =
                readable ? HashTextureContent(reinterpret_cast<const u8*>(info.guest_address), readable,
                                              info.num_bits)
                         : 0;
            image->checked_frame = frame;
            image->watched = false;
        }
    }
}

void TextureCache::UploadLevel(Image& image, u32 level, const u8* data, u32 pitch, u32 rows) {
    const auto& info = image.info;
    const auto* format = image.format;
    const u32 element_bytes = info.num_bits / 8;
    const GLsizei width = GLsizei(std::max(info.size.width >> level, 1u));
    const GLsizei height = GLsizei(std::max(info.size.height >> level, 1u));
    const u32 layers = image.target == GL_TEXTURE_3D ? std::max(info.size.depth >> level, 1u)
                       : image.target == GL_TEXTURE_2D ? 1u
                                                       : u32(info.resources.layers);
    if (format->compressed) {
        const u32 block_columns = (u32(width) + 3) / 4, block_rows = (u32(height) + 3) / 4;
        const size_t row_bytes = size_t(block_columns) * element_bytes;
#ifdef __SWITCH__
        if (image.half_wanted && image.target == GL_TEXTURE_2D && level == 0) {
            // Half resolution, split over three threads. The result is kept on the SD card by the source's hash:
            // re-encoding a 4096 atlas takes seconds, reading it back a few hundredths.
            const u32 out_columns = block_columns / 2, out_rows = block_rows / 2;
            const size_t stride = size_t(pitch) * element_bytes;
            const size_t out_row_bytes = size_t(out_columns) * 16;
            const bool bc3 = IsBc3(format);
            const u64 cache_key = HalfCacheKey(data, stride, row_bytes, block_rows, info.size.width, info.size.height, bc3);
            image.half_job = 0; // what was on its way was for the content before
            const bool whole = ShowWhole(image, data, stride, row_bytes, block_rows, cache_key, bc3) ||
                               (image.downscale == 0 && !ReplaceStorage(image, 1));
            if (!whole) {
            ++half_stats.waited;
            std::vector<u8> halved(out_row_bytes * out_rows);
            const std::string cached = HalfCachePath(cache_key);
            const u64 read_t0 = NxTick();
            const bool hit = ReadHalfCache(cached, cache_key, halved);
            g_nx_prof.half_read.fetch_add(NxTick() - read_t0, std::memory_order_relaxed);
            g_nx_prof.half_reads.fetch_add(1, std::memory_order_relaxed);
            if (!hit) {
                HalveBc7(data, stride, out_columns, out_rows, halved.data(), bc3);
                WriteHalfCache(cached, halved);
            }
            const u32 band = std::max<u32>(u32(UploadBand / std::max<size_t>(out_row_bytes, 1)), 4u);
            for (u32 row = 0; row < out_rows; row += band) {
                const u32 n = std::min(band, out_rows - row);
                gl::CompressedTexSubImage2D(GL_TEXTURE_2D, 0, 0, GLint(row * 4), GLsizei(out_columns * 4),
                                            GLsizei(n * 4), format->internal_format, GLsizei(out_row_bytes * n),
                                            halved.data() + size_t(row) * out_row_bytes);
            }
            KeepHalf(HalfMemoryKey(image), halved, out_row_bytes);
            static u32 hits = 0, misses = 0;
            ++(hit ? hits : misses);
            if (hits + misses <= 8 || (hits + misses) % 50 == 0) {
                nx_platform_trace("Texture: half-resolution cache %s (%u read, %u made)\n", hit ? "read" : "made",
                                  hits, misses);
            }
            static u32 logged = 0;
            if (logged < 8) {
                ++logged;
                nx_platform_trace("Texture: %ux%u %s at %#llx kept at half resolution (%u KiB on the GPU instead of %u)\n",
                                  info.size.width, info.size.height, bc3 ? "BC3" : "BC7", (unsigned long long)info.guest_address,
                                  unsigned(out_row_bytes * out_rows >> 10), unsigned(row_bytes * block_rows >> 10));
            }
            return;
            }
        }
#endif
        if (image.target == GL_TEXTURE_2D) {
            const size_t stride = size_t(pitch) * element_bytes;
            const u32 band_rows = std::max<u32>(u32(UploadBand / std::max<size_t>(row_bytes, 1)) & ~3u, 4u);
            for (u32 row = 0; row < block_rows; row += band_rows) {
                const u32 n = std::min(band_rows, block_rows - row);
                const GLint y = GLint(row * 4);
                const GLsizei h = std::min<GLsizei>(GLsizei(n * 4), height - y);
                const u8* band = data + size_t(row) * stride;
                if (stride != row_bytes) {
                    tight.resize(row_bytes * n);
                    for (u32 i = 0; i < n; ++i) {
                        std::memcpy(tight.data() + i * row_bytes, band + i * stride, row_bytes);
                    }
                    band = tight.data();
                }
                gl::CompressedTexSubImage2D(GL_TEXTURE_2D, GLint(level), 0, y, width, h,
                                            format->internal_format, GLsizei(row_bytes * n),
                                            band);
            }
            return;
        }
        tight.resize(row_bytes * block_rows * layers);
        for (u32 layer = 0; layer < layers; ++layer) {
            const u8* source = data + size_t(pitch) * rows * element_bytes * layer;
            u8* out = tight.data() + row_bytes * block_rows * layer;
            for (u32 row = 0; row < block_rows; ++row) {
                std::memcpy(out + row * row_bytes, source + size_t(row) * pitch * element_bytes,
                            row_bytes);
            }
        }
        const GLsizei bytes = GLsizei(tight.size());
        gl::CompressedTexSubImage3D(image.target, GLint(level), 0, 0, 0, width, height,
                                    GLsizei(layers), format->internal_format, bytes, tight.data());
        return;
    }
    if (format->conversion != TexelConversion::None) {
        const size_t bytes = size_t(pitch) * rows * layers * element_bytes;
        converted.assign(data, data + bytes);
        ConvertTexels(format->conversion, converted.data(), bytes);
        data = converted.data();
    }
    gl::PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl::PixelStorei(GL_UNPACK_ROW_LENGTH, GLint(pitch));
    gl::PixelStorei(GL_UNPACK_IMAGE_HEIGHT, GLint(rows));
    switch (image.target) {
    case GL_TEXTURE_1D:
        gl::TexSubImage1D(GL_TEXTURE_1D, GLint(level), 0, width, format->format, format->type,
                          data);
        break;
    case GL_TEXTURE_1D_ARRAY:
        gl::TexSubImage2D(GL_TEXTURE_1D_ARRAY, GLint(level), 0, 0, width, GLsizei(layers),
                          format->format, format->type, data);
        break;
    case GL_TEXTURE_2D: {
        if (image.odin720) {
            if (pitch < 1920 || rows < 1080 || !element_bytes) break;
            // Keep guest tiling, pitch and hashes intact. Reduce only the final linear upload.
            gl::PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            gl::PixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
            // Reuse the upload scratch. Uncompressed input lives in guest, scratch or converted.
            const bool fast = OdinPerf::Active();
            const u32 batch = fast ? std::min(144u, 768u/element_bytes) : 24u;
            tight.resize(size_t(1280) * batch * element_bytes);
            for (u32 y = 0; y < 720; y += batch) {
                const u32 lines = std::min(batch,720u-y);
                for (u32 j = 0; j < lines; ++j) {
                    const u8* src = data + size_t(OdinResolution::SourcePixel(y+j)) * pitch * element_bytes;
                    u8* dst = tight.data() + size_t(j)*1280*element_bytes;
                    if (fast) OdinPerf::Reduce(dst,src,element_bytes);
                    else for (u32 x=0; x<1280; ++x)
                        std::memcpy(dst+x*element_bytes,src+OdinResolution::SourcePixel(x)*element_bytes,element_bytes);
                }
                gl::TexSubImage2D(GL_TEXTURE_2D, 0, 0, GLint(y), 1280, GLsizei(lines), format->format, format->type, tight.data());
            }
            break;
        }
        const size_t row_bytes = size_t(pitch) * element_bytes;
        const u32 band_rows = std::max<u32>(u32(UploadBand / std::max<size_t>(row_bytes, 1)), 1u);
        for (u32 row = 0; row < u32(height); row += band_rows) {
            const GLsizei h = GLsizei(std::min<u32>(band_rows, u32(height) - row));
            gl::TexSubImage2D(GL_TEXTURE_2D, GLint(level), 0, GLint(row), width, h, format->format,
                              format->type, data + row_bytes * row);
        }
        break;
    }
    default:
        gl::TexSubImage3D(image.target, GLint(level), 0, 0, 0, width, height, GLsizei(layers),
                          format->format, format->type, data);
        break;
    }
    gl::PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    gl::PixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
}

/// The game's glyph texture (2048x2048, 32-bit, tile mode 14) sits at a base that is 32 KiB past a 64 KiB boundary in
/// some runs. Its tiled data then starts 16 KiB after the base: checked against three dumps from the Switch (bases
/// ...e0000: no shift, ...e8000 and ...d8000: 16 KiB, every glyph matching). Read without the shift the letters came
/// out scrambled in some runs only, depending on where the game's memory landed.
static u64 MisalignedMacroShift(const VideoCore::ImageInfo& info, u32 level) {
#ifndef __SWITCH__
    (void)info;
    (void)level;
    return 0;
#else
    if (level != 0 || !info.props.is_tiled || u32(info.tile_mode) != 14 || info.num_bits != 32 ||
        (info.guest_address & 0xFFFF) != 0x8000) {
        return 0;
    }
    static bool logged = false;
    if (!logged) {
        logged = true;
        nx_platform_trace("Texture: %ux%u tile 14 at %#llx is 32 KiB past a 64 KiB boundary: read 16 KiB further on\n",
                          info.size.width, info.size.height, (unsigned long long)info.guest_address);
    }
    return 0x4000;
#endif
}

void TextureCache::Upload(Image& image) {
    const auto& info = image.info;
#ifdef __SWITCH__
    // The whole-content check compares against what is uploaded now. Before, its first visit only took a baseline: a
    // character atlas replaced (under unchanged sample windows) between this upload and that visit stayed stale for
    // good. Hashed before the upload reads guest memory, so a write racing the upload is seen at the next check.
    if (!info.props.is_depth && !IsGlyphAtlas(image)) {
        const u64 readable = ReadableSize(info.guest_address, info.guest_size);
        if (readable && readable <= (32ull << 20)) {
            image.full_hash = XXH3_64bits(reinterpret_cast<const u8*>(info.guest_address), readable);
            image.full_checked_frame = frame ? frame : 1;
            if (image.half_wanted && readable == info.guest_size && UploadHalfFromMemory(image)) return;
        }
    }
    struct BigTime { // how long a big texture kept the frame
        const bool big;
        const u64 start = NxTick();
        ~BigTime() {
            if (!big) return;
            const u64 took = NxTick() - start;
            half_stats.ticks += took;
            half_stats.worst = std::max(half_stats.worst, took);
        }
    } big_time{image.half_wanted};
#endif
    const u32 block = info.props.is_block ? 4 : 1;
    const u32 element_bytes = info.num_bits / 8;
    const auto* guest = reinterpret_cast<const u8*>(info.guest_address);
    const u32 slices = info.props.is_volume ? info.size.depth : info.resources.layers;
    const TilingParams tiling{info.tile_mode, info.array_mode, info.num_bits, info.num_samples,
                              info.alt_tile,  info.bank_swizzle};
    state.BindForEdit(image.target, image.handle);
    for (u32 level = 0; level < info.resources.levels; ++level) {
        const auto& layout = info.mips_layout[level];
        const u32 pitch = std::max((layout.pitch + block - 1) / block, 1u);
        u32 rows = std::max((layout.height + block - 1) / block, 1u);
        if (!info.props.is_tiled) {
            // layout.height is padded for block images; layout.size has the real row count.
            const u32 level_slices =
                info.props.is_volume ? std::max(info.size.depth >> level, 1u) : info.resources.layers;
            rows = std::max(u32(layout.size / (u64(pitch) * element_bytes * level_slices)), 1u);
        }
        const u8* source = guest + layout.offset + MisalignedMacroShift(info, level);
        const u64 size = ReadableSize(VAddr(source), layout.size);
        if (size == 0) {
            continue;
        }
        if (info.props.is_tiled) {
            scratch.resize(size_t(pitch) * rows * element_bytes * slices);
#ifdef __SWITCH__
            // Detile deliberately skips out-of-range elements. The scratch
            // buffer is reused across unrelated textures; clear it when a
            // source is partial so skipped elements cannot contain old pixels.
            // Font atlases also get a clean buffer for the shifted tile layout.
            if (size < layout.size || IsGlyphAtlas(image)) {
                std::fill(scratch.begin(), scratch.end(), u8{0});
            }
#endif
            const SurfaceTiler tiler{tiling, pitch, rows};
#ifdef __SWITCH__
            if (size >= (2ull << 20) && slices == 1 && rows >= 256) {
                if (!bands) bands = std::make_unique<BandPool>([](int k) { nx_platform_use_core_first(k == 0 ? 1 : 3); });
                constexpr u32 BandRows = 64;
                bands->Run((rows + BandRows - 1) / BandRows, [&](u32 band) {
                    tiler.Detile(source, size, scratch.data(), 1, band * BandRows, std::min((band + 1) * BandRows, rows));
                });
            } else
#endif
            tiler.Detile(source, size, scratch.data(), slices);
            UploadLevel(image, level, scratch.data(), pitch, rows);
        } else {
            if (size < u64(pitch) * rows * element_bytes) {
                continue;
            }
            UploadLevel(image, level, source, pitch, rows);
        }
    }
}

Image* TextureCache::FindTexture(const AmdGpu::Image& sharp, const Shader::ImageResource& desc) {
    const u64 key = ResolveKey(ResolvedKind::Texture, &sharp, sizeof(sharp),
                               u64(desc.is_depth) | u64(desc.is_array) << 1);
    Image* image = Resolved(key);
    if (!image) {
        const VideoCore::ImageInfo info{sharp, desc};
#ifdef __SWITCH__
        // Diagnostics: the descriptors of 2048x2048 32-bit tiled textures (the glyph texture), each base once.
        if (info.size.width == 2048 && info.size.height == 2048 && info.num_bits == 32 && info.props.is_tiled) {
            static VAddr seen[16];
            static u32 count = 0;
            bool known = false;
            for (u32 i = 0; i < count; ++i) known = known || seen[i] == info.guest_address;
            if (!known && count < 16) {
                seen[count++] = info.guest_address;
                u32 raw[8];
                std::memcpy(raw, &sharp, sizeof(raw));
                nx_platform_trace("Texture: T# base %#llx tile %u alt %u swizzle %u levels %u-%u pitch %u words "
                                  "%08x %08x %08x %08x %08x %08x %08x %08x\n",
                                  (unsigned long long)info.guest_address, u32(info.tile_mode), info.alt_tile ? 1 : 0,
                                  u32(info.bank_swizzle), u32(sharp.base_level), u32(sharp.last_level), info.pitch,
                                  raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6], raw[7]);
            }
        }
#endif
        image = Find(info, ImageTarget(sharp.GetViewType(desc.is_array)), false);
        if (image) {
            Remember(key, image);
        }
    }
    if (image) {
        Refresh(*image);
    }
    return image;
}

void TextureCache::ApplyView(Image& image, GLuint unit, const SampledView& view) {
    if (image.view == view) {
        return;
    }
    state.ActiveTexture(unit);
    if (image.view.swizzle != view.swizzle) {
        if (gles) {
            gl::TexParameteri(image.target, GL_TEXTURE_SWIZZLE_R, view.swizzle[0]);
            gl::TexParameteri(image.target, GL_TEXTURE_SWIZZLE_G, view.swizzle[1]);
            gl::TexParameteri(image.target, GL_TEXTURE_SWIZZLE_B, view.swizzle[2]);
            gl::TexParameteri(image.target, GL_TEXTURE_SWIZZLE_A, view.swizzle[3]);
        } else {
            gl::TexParameteriv(image.target, GL_TEXTURE_SWIZZLE_RGBA, view.swizzle.data());
        }
    }
    if (image.view.base_level != view.base_level) {
        gl::TexParameteri(image.target, GL_TEXTURE_BASE_LEVEL, view.base_level);
    }
    if (image.view.max_level != view.max_level) {
        gl::TexParameteri(image.target, GL_TEXTURE_MAX_LEVEL, view.max_level);
    }
    image.view = view;
}

Image* TextureCache::FindColorTarget(const AmdGpu::ColorBuffer& buffer, AmdGpu::CbDbExtent hint) {
    const u64 key = ResolveKey(ResolvedKind::Color, &buffer, sizeof(buffer), hint.raw);
    Image* image = Resolved(key);
    if (!image) {
        const VideoCore::ImageInfo info{buffer, hint};
        image = Find(info, GL_TEXTURE_2D, true);
        if (image) {
            Remember(key, image);
        }
    }
    if (image) {
        Refresh(*image);
        MarkTarget(*image);
    }
    return image;
}

Image* TextureCache::FindDepthTarget(const AmdGpu::DepthBuffer& buffer, u32 num_slices,
                                     VAddr htile_address, AmdGpu::CbDbExtent hint) {
    const u64 key = ResolveKey(ResolvedKind::Depth, &buffer, sizeof(buffer),
                               (u64(hint.raw) | u64(num_slices) << 32) ^ htile_address);
    Image* image = Resolved(key);
    if (!image) {
        const VideoCore::ImageInfo info{buffer, num_slices, htile_address, hint};
        image = Find(info, GL_TEXTURE_2D, true);
        if (image) {
            Remember(key, image);
        }
    }
    if (image) {
        Refresh(*image);
        MarkTarget(*image);
    }
    return image;
}

Image* TextureCache::FindDisplayBuffer(const Libraries::VideoOut::BufferAttributeGroup& group,
                                       VAddr address) {
    const VideoCore::ImageInfo info{group, address};
    Image* image = nullptr;
    if (const auto it = images.find(address); it != images.end()) {
        for (auto& candidate : it->second) {
            if (candidate->gpu_written && candidate->target == GL_TEXTURE_2D) {
                image = candidate.get();
            }
        }
    }
    if (!image) {
        for (const auto& [base, list] : images) {
            if (base > address || address - base >= 0x10000) {
                continue;
            }
            for (const auto& candidate : list) {
                if (candidate->gpu_written && candidate->target == GL_TEXTURE_2D &&
                    candidate->info.size.width == info.size.width &&
                    candidate->info.size.height == info.size.height) {
                    image = candidate.get();
                }
            }
        }
    }
    image = image ? image : Find(info, GL_TEXTURE_2D, false);
    if (image) {
        Refresh(*image);
    }
    return image;
}

Image* TextureCache::FindAt(VAddr address, u64 size) {
    const auto it = images.find(address);
    if (it == images.end()) {
        return nullptr;
    }
    for (auto& image : it->second) {
        if (image->gpu_written && image->info.guest_size == size) {
            return image.get();
        }
    }
    return nullptr;
}

void TextureCache::QueueUnmap(VAddr address, u64 size) {
    std::scoped_lock lock{unmap_mutex};
    pending_unmaps.emplace_back(address, size);
}

void TextureCache::Sweep(u64 max_unused_frames) {
    const u64 limit = max_unused_frames == ~0ull ? UnusedFramesBeforeEviction : max_unused_frames;
    std::vector<std::pair<VAddr, u64>> unmaps;
    {
        std::scoped_lock lock{unmap_mutex};
        if (max_unused_frames == ~0ull) unmaps.swap(pending_unmaps);
    }
    const auto dead = [&](const Image& image) {
        // During allocation a caller can still hold this frame's images. Only
        // reclaim cold copies that can be reconstructed from guest memory.
        if (max_unused_frames != ~0ull && image.gpu_written) return false;
        if (frame - image.last_used_frame > limit) {
            return true;
        }
        const VAddr begin = image.info.guest_address;
        const VAddr end = begin + image.info.guest_size;
        return std::ranges::any_of(unmaps, [&](const auto& range) {
            return begin < range.first + range.second && range.first < end;
        });
    };
    bool destroyed = false;
    for (auto it = images.begin(); it != images.end();) {
        auto& list = it->second;
        for (auto image = list.begin(); image != list.end();) {
            if (!dead(**image)) {
                ++image;
                continue;
            }
            if (on_destroy) {
                on_destroy((*image)->handle);
            }
            destroyed = true;
            gl::DeleteTextures(1, &(*image)->handle);
            image = list.erase(image);
        }
        it = list.empty() ? images.erase(it) : std::next(it);
    }
    if (destroyed) {
        ++resolve_generation;
        state.ForgetTextures();
#ifdef __SWITCH__
        // A critically full arena needs the deleted GL storage back before the
        // next C++ allocation; otherwise bad_alloc can bypass the GL OOM retry.
        if (max_unused_frames == 2) gl::Finish();
#endif
    }
}

#ifdef __SWITCH__
extern "C" void dcp_graphics_recovery_request() {
    int expected = manual_graphics_recovery.load(std::memory_order_acquire);
    while (expected == 0 || expected == 3) {
        if (manual_graphics_recovery.compare_exchange_weak(expected, 1, std::memory_order_acq_rel)) return;
    }
}
extern "C" int dcp_graphics_recovery_status() {
    return manual_graphics_recovery.load(std::memory_order_acquire);
}
#endif

#ifdef __SWITCH__
// PS4NX: with log recording on, a line every ten seconds: the time of day, the frame rate and where the time went, so a
// log of a long session shows when it slowed down and what was slow. Called once a game frame, on the GPU thread.
static void LogPerformance(u64 frame) {
    if (!nx_platform_logging_enabled()) return;
    static NxProfReader reader;
    static u64 window_start = 0, prior = 0, worst = 0;
    static unsigned frames = 0, over18 = 0, over25 = 0, over34 = 0, over50 = 0, over100 = 0;
    static u64 last_vblank_wait = 0;
    static const u64 freq = [] {
        u64 v;
        __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v));
        return v ? v : 19200000ull;
    }();
    const u64 now = NxTick();
    if (!window_start) {
        window_start = prior = now;
        reader.Take();
        return;
    }
    const u64 gap = now - prior;
    prior = now;
    ++frames;
    over18 += gap > freq * 18 / 1000;
    over25 += gap > freq * 25 / 1000;
    over34 += gap > freq * 34 / 1000;
    over50 += gap > freq * 50 / 1000;
    over100 += gap > freq / 10;
    worst = std::max(worst, gap);
    if (now - window_start < freq * 10) return;
    const double seconds = double(now - window_start) / double(freq);
    const NxProfMs p = reader.Take();
    const double n = double(frames);
    const u64 vblank = DcpStats::vblank_wait_ns.load(std::memory_order_relaxed);
    nx_platform_trace("Perf: %s fps=%.1f worst=%.0fms late18=%u late25=%u late34=%u late50=%u late100=%u of %u frames "
                      "in %.1fs (frame %llu)\n",
                      nx_platform_clock_text(), n / seconds, double(worst) * 1000.0 / double(freq), over18, over25, over34, over50,
                      over100, frames, seconds, (unsigned long long)frame);
    // Per frame, in ms. draw + cs + present near the frame time: the GPU thread sets the pace; swap: the GPU itself is
    // waited on; both small: the game's own threads do (see CPU:). idle: what the game waited for the next frame.
    nx_platform_trace("PerfMs: draw=%.2f present=%.2f swap=%.2f cs=%.2f vblankwait=%.2f draws=%.0f | shader=%.2f target=%.2f "
                      "bind=%.2f vertex=%.2f stream=%.2f state=%.2f gl=%.2f texcheck=%.2f | sdread=%llu (%.0fms)\n",
                      p.draw / n, p.present / n, p.swap / n, p.cs / n, double(vblank - last_vblank_wait) / 1e6 / n,
                      double(p.draw_count) / n, p.shd / n, p.tgt / n, p.stg / n, p.vtx / n, p.cmt / n, p.st / n, p.gl_draw / n,
                      p.refresh / n, (unsigned long long)p.half_reads, p.half_read);
    last_vblank_wait = vblank;
    nx_platform_trace("PerfTex: big textures from memory %u, in the background %u (made %u, in place %u), waited for %u | "
                      "untiling and upload %.0fms, worst %.0fms\n",
                      half_stats.memory, half_stats.background + half_stats.made, half_stats.made, half_stats.swapped, half_stats.waited,
                      double(half_stats.ticks) * 1000.0 / double(freq), double(half_stats.worst) * 1000.0 / double(freq));
    half_stats = {};
    nx_platform_trace("PerfDraw: draws=%.0f kept=%.0f (textures too %.0f) merged %.0f into %.0f | constants=%.0f kept=%.0f, textures "
                      "looked up=%.0f kept=%.0f | gpu still busy %.1fms after a frame, over 4ms in %llu of %llu\n",
                      double(p.draw_count) / n, double(p.repeats) / n, double(p.repeats_ps) / n, double(p.batched) / n,
                      double(p.batches) / n, double(p.buffers) / n, double(p.buffers_kept) / n, double(p.textures) / n,
                      double(p.textures_kept) / n, p.gpu_frames ? p.gpu_after / double(p.gpu_frames) : 0.0,
                      (unsigned long long)p.gpu_late, (unsigned long long)p.gpu_frames);
    nx_platform_cpu_report();
    nx_platform_trace("PerfHw: %s\n", nx_platform_hardware_text());
    window_start = now;
    frames = over18 = over25 = over34 = over50 = over100 = 0;
    worst = 0;
}
#endif

void TextureCache::NextFrame() {
    ++frame;
#ifdef __SWITCH__
    LogPerformance(frame);
    FinishHalfJob();
    if (OdinPerf::Odin()) {
        // Frame submission intervals, including stalls. No sorting on the render thread.
        static u64 prior = 0, worst = 0;
        static unsigned intervals = 0, over33 = 0, over50 = 0, over100 = 0;
        const u64 now = NxTick();
        if (prior && now >= prior) {
            const u64 gap = now - prior;
            ++intervals;
            over33 += gap > 640000;
            over50 += gap > 960000;
            over100 += gap > 1920000;
            worst = std::max(worst, gap);
        }
        prior = now;
        if (frame % 600 == 0) {
            nx_platform_trace("OdinPacing: frame=%llu n=%u over33.33=%u over50=%u over100=%u worst=%.2fms\n",
                (unsigned long long)frame,intervals,over33,over50,over100,double(worst)/19200.0);
            intervals = over33 = over50 = over100 = 0;
            worst = 0;
        }
    }
    int requested = 1;
    if (manual_graphics_recovery.compare_exchange_strong(requested, 2, std::memory_order_acq_rel)) {
        uint64_t free_before = 0, largest_before = 0, used_before = 0;
        nx_large_arena_stats(&used_before, &free_before, &largest_before, nullptr, nullptr);
        unsigned atlases = 0, reset_count = 0;
        nx_platform_trace("GraphicsRecovery: begin frame=%llu arena_used=%llu free=%llu largest=%llu\n", (unsigned long long)frame, (unsigned long long)used_before, (unsigned long long)free_before, (unsigned long long)largest_before);
        // Only the render thread may touch GL or the texture map. Finish prior
        // draws, keep render targets and recent art, reclaim cold sampled images.
        gl::Finish();
        std::vector<u8>().swap(scratch);
        std::vector<u8>().swap(tight);
        std::vector<u8>().swap(converted);
        Sweep(2);
        for (auto& [address, list] : images) {
            (void)address;
            for (auto& image : list) {
                const auto& info = image->info;
                if (info.props.is_depth) continue;
                // A font texture the GPU wrote once is rebuilt from guest memory too (see Refresh).
                if (image->gpu_written && GlyphAtlasLayout(info)) ReleaseGpuCopy(*image);
                if (image->gpu_written) continue;
                const bool atlas = IsGlyphAtlas(*image);
                const bool text_candidate = !info.props.is_block &&
                    HashedWhole(info.num_bits, info.guest_size);
                if (!atlas && !text_candidate && image->retry.CanTry(frame) &&
                    image->handle && image->content_hash) continue;
                // Never delete a render target. Recreate only the known
                // sampled glyph atlas; other candidates re-upload on next use.
                ++reset_count;
                if (atlas) ++atlases;
                if (atlas && image->handle) {
                    if (on_destroy) on_destroy(image->handle);
                    gl::DeleteTextures(1, &image->handle);
                    image->handle = 0;
                    image->view = SampledView{};
                }
                image->content_hash = 0;
                image->full_hash = 0;
                image->sampled_hash = 0;
                image->full_checked_frame = 0;
                image->checked_frame = ~0ull;
                image->watched = false;
                image->stable_checks = 0;
                image->retry.Succeeded();
            }
        }
        ++resolve_generation;
        state.ForgetTextures();
        gl::Finish();
        uint64_t free_after = 0, largest_after = 0, used_after = 0;
        nx_large_arena_stats(&used_after, &free_after, &largest_after, nullptr, nullptr);
        nx_platform_trace("GraphicsRecovery: cleanup complete; atlases=%u reset=%u arena_used=%llu free=%llu largest=%llu\n", atlases, reset_count, (unsigned long long)used_after, (unsigned long long)free_after, (unsigned long long)largest_after);
        manual_graphics_recovery.store(3, std::memory_order_release);
    }
#endif
    bool has_unmaps;
    {
        std::scoped_lock lock{unmap_mutex};
        has_unmaps = !pending_unmaps.empty();
    }
#ifdef __SWITCH__
    constexpr u64 SweepMask = 63;
#else
    constexpr u64 SweepMask = 255;
#endif
    if (has_unmaps || (frame & SweepMask) == 0) {
        Sweep();
    }
#ifdef __SWITCH__
    if ((frame & 15) == 0) {
        uint64_t arena_used = 0, arena_free = 0, largest_free = 0;
        nx_large_arena_stats(&arena_used, &arena_free, &largest_free, nullptr, nullptr);
        if (arena_used + arena_free >= (128ull << 20)) {
            // The crash log ended at 793/800 MiB with a zero-MiB free span:
            // a C++ allocation failed without going through GL's OOM handler.
            // Preserve images touched in the last two frames and GPU-written
            // render targets; other sampled images can be rebuilt on demand.
            if (arena_free < (32ull << 20) && largest_free < (8ull << 20)) {
                Sweep(2);
            } else if ((frame & SweepMask) == 0 &&
                       arena_free < (192ull << 20) && largest_free < (32ull << 20)) {
                Sweep(60);
            }
        }
    }
#endif
#ifdef __SWITCH__
    // A four-character local party may keep more textures live for hours. Sample
    // residency infrequently so the last log shows whether cache growth or arena
    // fragmentation preceded a HOME-screen exit, even without a GL OOM message.
    if (frame % 600 == 0) {
        const u64 report_start = NxTick();
        size_t count = 0, targets = 0, missing = 0;
        uint64_t guest_bytes = 0, target_bytes = 0;
        for (const auto& [address, list] : images) {
            (void)address;
            for (const auto& image : list) {
                ++count;
                guest_bytes += image->info.guest_size;
                if (image->gpu_written) {
                    ++targets;
                    target_bytes += image->info.guest_size;
                }
                if (!image->handle) ++missing;
            }
        }
        static uint64_t heap_total = 0, heap_free = 0;
        uint64_t arena_used = 0, arena_free = 0, arena_big = 0;
        int arena_allocations = 0, arena_spans = 0;
        // Walks the whole heap under its lock: every sixth report only, the value in between is the last one.
        if (frame % 3600 == 0 || heap_total == 0) nx_platform_heap_info(&heap_total, &heap_free);
        nx_large_arena_stats(&arena_used, &arena_free, &arena_big,
                             &arena_allocations, &arena_spans);
        nx_platform_trace("TextureCache: frame=%llu images=%zu guest=%lluMiB targets=%zu/%lluMiB missing=%zu heap_free=%lluMiB arena=%llu/%lluMiB big=%lluMiB spans=%d/%d\n",
                          (unsigned long long)frame, count,
                          (unsigned long long)(guest_bytes >> 20), targets,
                          (unsigned long long)(target_bytes >> 20), missing,
                          (unsigned long long)(heap_free >> 20),
                          (unsigned long long)(arena_used >> 20),
                          (unsigned long long)((arena_used + arena_free) >> 20),
                          (unsigned long long)(arena_big >> 20),
                          arena_allocations, arena_spans);
        if (OdinPerf::Odin()) {
        // PS4NX: where the GPU thread's time went over these 600 frames, in ms a frame (CNTPCT at 19.2 MHz):
        // draw = draws handled (CPU work of the GPU thread), present = frame shown (waits on the GPU, swap
        // included), cs = compute shaders run on the CPU. Together near the frame time: the GPU thread sets the pace;
        // well below it: the game's own threads (the CPU) do.
        static u64 last[4]{}, last_wall{};
        const u64 now[4] = {g_nx_prof.draw.load(), g_nx_prof.present.load(), g_nx_prof.cs.load(), g_nx_prof.cs_count.load()};
        const u64 wall = NxTick();
        const auto ms = [&](int i) { return double(now[i] - last[i]) / 19200.0 / 600.0; };
        const double frame_ms = last_wall ? double(wall - last_wall) / 19200.0 / 600.0 : 0.0;
        nx_platform_trace("Prof: frame=%llu fps=%.1f frame=%.2fms draw=%.2fms present=%.2fms cs=%.2fms cs_dispatches=%llu (per frame)\n",
                          (unsigned long long)frame, frame_ms > 0 ? 1000.0 / frame_ms : 0.0, frame_ms, ms(0), ms(1), ms(2),
                          (unsigned long long)((now[3] - last[3]) / 600));
        for (int i = 0; i < 4; ++i) last[i] = now[i];
        last_wall = wall;
        if (OdinPerf::Odin()) {
            // Where draw time goes: shader lookup, render targets, textures/staging, vertices, uniforms, state, GL call.
            static u64 dl[8]{};
            static u64 prev_draws = 0;
            const u64 dn[8] = {g_nx_prof.draw_count.load(), g_nx_prof.shd.load(), g_nx_prof.tgt.load(), g_nx_prof.stg.load(),
                               g_nx_prof.vtx.load(), g_nx_prof.cmt.load(), g_nx_prof.st.load(), g_nx_prof.gl_draw.load()};
            const auto dms = [&](int i) { return double(dn[i] - dl[i]) / 19200.0 / 600.0; };
            nx_platform_trace("ProfDraw: draws=%llu shader=%.2f targets=%.2f bind=%.2f vertex=%.2f uniform=%.2f state=%.2f gl=%.2f (ms per frame)\n",
                              (unsigned long long)((dn[0] - dl[0]) / 600), dms(1), dms(2), dms(3), dms(4), dms(5), dms(6), dms(7));
            for (int i = 0; i < 8; ++i) dl[i] = dn[i];
            static u64 rl[2]{};
            const u64 rn[2] = {g_nx_prof.repeats.load(), g_nx_prof.repeats_ps.load()};
            nx_platform_trace("ProfRepeat: draws=%llu kept_state=%llu kept_textures=%llu (per frame)\n",
                              (unsigned long long)((dn[0] - prev_draws) / 600),
                              (unsigned long long)((rn[0] - rl[0]) / 600), (unsigned long long)((rn[1] - rl[1]) / 600));
            prev_draws = dn[0];
            for (int i = 0; i < 2; ++i) rl[i] = rn[i];
            static u64 bl[7]{};
            const u64 bn[7] = {g_nx_prof.stg.load(), g_nx_prof.stg_vs.load(), g_nx_prof.buffers.load(),
                               g_nx_prof.buffers_kept.load(), g_nx_prof.buffer_bytes.load(), g_nx_prof.textures.load(),
                               g_nx_prof.textures_kept.load()};
            const auto per_frame = [&](int i) { return (unsigned long long)((bn[i] - bl[i]) / 600); };
            const double vs_ms = double(bn[1] - bl[1]) / 19200.0 / 600.0;
            nx_platform_trace("ProfBind: vs=%.2f ps=%.2f ms, constant buffers=%llu kept=%llu read=%llu KB, textures "
                              "looked up=%llu kept=%llu (per frame)\n",
                              vs_ms, double(bn[0] - bl[0]) / 19200.0 / 600.0 - vs_ms, per_frame(2), per_frame(3),
                              per_frame(4) / 1024, per_frame(5), per_frame(6));
            for (int i = 0; i < 7; ++i) bl[i] = bn[i];
            static u64 ml[3]{};
            const u64 mn[3] = {g_nx_prof.batched.load(), g_nx_prof.batches.load(), g_nx_prof.batch_time.load()};
            nx_platform_trace("ProfMerge: %llu small draws became %llu (%.2f ms per frame to issue)\n",
                              (unsigned long long)((mn[0] - ml[0]) / 600), (unsigned long long)((mn[1] - ml[1]) / 600),
                              double(mn[2] - ml[2]) / 19200.0 / 600.0);
            for (int i = 0; i < 3; ++i) ml[i] = mn[i];
            static u64 gl_[3]{};
            const u64 gn[3] = {g_nx_prof.gpu_after.load(), g_nx_prof.gpu_frames.load(), g_nx_prof.gpu_late.load()};
            const u64 sent = gn[1] - gl_[1];
            nx_platform_trace("ProfGpu: still drawing %.1f ms after a frame was sent, over 4 ms in %llu of %llu frames\n",
                              sent ? double(gn[0] - gl_[0]) / 19200.0 / double(sent) : 0.0,
                              (unsigned long long)(gn[2] - gl_[2]), (unsigned long long)sent);
            for (int i = 0; i < 3; ++i) gl_[i] = gn[i];
            nx_platform_trace("Shaders: built=%u (%.0f ms, worst %.0f ms) from SD cache=%u\n", OdinPerf::programs_built,
                              OdinPerf::program_build_ms, OdinPerf::program_worst_ms, OdinPerf::programs_loaded);
            OdinPerf::programs_built = OdinPerf::programs_loaded = 0;
            OdinPerf::program_build_ms = OdinPerf::program_worst_ms = 0;
        }
        // Which threads used the CPU over these frames (busiest ten, % of one core): the game's own threads that
        // set the pace show near 100%.
        if (OdinPerf::Active()) {
            const unsigned q = OdinPerf::shader_queries, h = OdinPerf::shader_hits;
            nx_platform_trace("OdinCache: frame=%llu queries=%u hits=%u slow=%u\n",
                              (unsigned long long)frame, q, h, q-h);
            OdinPerf::shader_queries = OdinPerf::shader_hits = 0;
        }
        nx_platform_cpu_report();
        nx_platform_trace("Report: %.2f ms on the render thread\n", double(NxTick() - report_start) / 19200.0);
        }
    }
#endif
}

void TextureCache::RegisterMeta(VAddr address) {
    if (address != 0) {
        meta.try_emplace(address, false);
    }
}

bool TextureCache::ClearMeta(VAddr address) {
    const auto it = meta.find(address);
    if (it == meta.end()) {
        return false;
    }
    it->second = true;
    return true;
}

bool TextureCache::IsMeta(VAddr address) const {
    return meta.contains(address);
}

bool TextureCache::IsMetaCleared(VAddr address) const {
    const auto it = meta.find(address);
    return it != meta.end() && it->second;
}

void TextureCache::TouchMeta(VAddr address) {
    if (const auto it = meta.find(address); it != meta.end()) {
        it->second = false;
    }
}

} // namespace OpenGL

