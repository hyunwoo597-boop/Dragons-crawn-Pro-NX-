// SPDX-License-Identifier: GPL-2.0-or-later
// Small draws that differ only in their vertices, gathered into one. An Odin Sphere fight draws about 1,300 quads per
// frame, each with up to five vertex streams of a few dozen bytes; most follow a draw with the same shaders, textures,
// constants and blending. Their vertices are packed together here and leave in order as one triangle list, so the
// picture is the same. No GL calls, so it can be tested headless.
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <span>
#include <vector>
#include "common/types.h"

namespace OpenGL {

class DrawBatch {
public:
    enum class Topology : u8 { TriangleList, TriangleStrip, TriangleFan };
    enum class Result : u8 {
        Added,
        Full,  ///< issue what is held and try again: no room, or another vertex layout
        Unfit, ///< this draw has to be issued by itself
    };

    /// One vertex attribute of a draw, in guest memory.
    struct Source {
        const u8* data;    ///< vertex 0
        u64 size;          ///< readable from there
        const void* format; ///< identity only
        u32 stride;        ///< 0: every vertex reads the same element
        u32 bytes;         ///< of one element
        u32 location;
    };
    struct Attribute {
        const void* format;
        u32 bytes;
        u32 location;
        u32 offset;
        bool operator==(const Attribute&) const = default;
    };

    static constexpr u32 MaxAttributes = 16;
    static constexpr u32 MaxIndicesPerDraw = 256;
    static constexpr u32 MaxBytes = 512 * 1024;
    static constexpr u32 MaxIndices = 32 * 1024;

    /// `indices` null: vertices 0, 1, 2... `restart` as the largest index refuses the draw when it is in use.
    template <typename Index>
    Result Add(Topology topology, const Index* source, u32 count, bool restart, bool provoking_first,
               u32 first_vertex, std::span<const Source> sources) {
        if (count < 3 || count > MaxIndicesPerDraw || sources.empty() || sources.size() > MaxAttributes) {
            return Result::Unfit;
        }
        std::array<u32, MaxIndicesPerDraw> corners;
        u32 low = std::numeric_limits<u32>::max();
        u32 high = 0;
        for (u32 i = 0; i < count; ++i) {
            const u32 corner = source ? u32(source[i]) : i;
            if (restart && source && corner == std::numeric_limits<Index>::max()) {
                return Result::Unfit;
            }
            corners[i] = corner;
            low = std::min(low, corner);
            high = std::max(high, corner);
        }
        const u32 used = high - low + 1;
        if (high - low >= 2 * count) {
            return Result::Unfit; // far apart: copying what lies between costs more than a draw
        }
        const u64 last = u64(high) + first_vertex;
        for (const auto& attribute : sources) {
            if (last * attribute.stride + attribute.bytes > attribute.size) {
                return Result::Unfit;
            }
        }
        if (!SameLayout(sources)) {
            if (!Empty()) {
                return Result::Full;
            }
            SetLayout(sources);
        }
        const u32 triangles = topology == Topology::TriangleList ? count / 3 : count - 2;
        if (u64(vertex_count + used) * stride > MaxBytes || indices.size() + triangles * 3 > MaxIndices) {
            return Result::Full;
        }
        if (vertices.empty()) {
            vertices.resize(MaxBytes);
            indices.reserve(MaxIndices);
        }
        const u64 begin = u64(low) + first_vertex;
        u8* const target = vertices.data() + size_t(vertex_count) * stride;
        for (u32 a = 0; a < layout_size; ++a) {
            CopyElements(target + layout[a].offset, sources[a], begin, used);
        }
        const u32 base = vertex_count - low; // wraps back when a corner is added
        const auto emit = [&](u32 a, u32 b, u32 c) {
            indices.push_back(base + corners[a]);
            indices.push_back(base + corners[b]);
            indices.push_back(base + corners[c]);
        };
        // The corner that flat shading takes stays first or last, as in the original primitive.
        switch (topology) {
        case Topology::TriangleList:
            for (u32 i = 0; i < triangles; ++i) {
                emit(i * 3, i * 3 + 1, i * 3 + 2);
            }
            break;
        case Topology::TriangleStrip:
            for (u32 i = 0; i < triangles; ++i) {
                if (i % 2 == 0) {
                    emit(i, i + 1, i + 2);
                } else if (provoking_first) {
                    emit(i, i + 2, i + 1);
                } else {
                    emit(i + 1, i, i + 2);
                }
            }
            break;
        case Topology::TriangleFan:
            for (u32 i = 0; i < triangles; ++i) {
                if (provoking_first) {
                    emit(i + 1, i + 2, 0);
                } else {
                    emit(0, i + 1, i + 2);
                }
            }
            break;
        }
        vertex_count += used;
        ++draw_count;
        return Result::Added;
    }

    /// Before the vertices leave for a buffer where they begin at element `first`.
    std::span<const u32> IndicesFrom(u32 first) {
        for (u32& index : indices) {
            index += first;
        }
        return indices;
    }
    std::span<const u8> Vertices() const {
        return {vertices.data(), size_t(vertex_count) * stride};
    }
    /// A power of two: a ring offset aligned to it is a whole number of vertices.
    u32 Stride() const {
        return stride;
    }
    std::span<const Attribute> Layout() const {
        return {layout.data(), layout_size};
    }
    u32 Draws() const {
        return draw_count;
    }
    bool Empty() const {
        return draw_count == 0;
    }
    /// Keeps the layout: the next batch usually has the same.
    void Clear() {
        indices.clear();
        vertex_count = 0;
        draw_count = 0;
    }

private:
    bool SameLayout(std::span<const Source> sources) const {
        if (sources.size() != layout_size) {
            return false;
        }
        for (u32 a = 0; a < layout_size; ++a) {
            if (layout[a].format != sources[a].format || layout[a].location != sources[a].location ||
                layout[a].bytes != sources[a].bytes) {
                return false;
            }
        }
        return true;
    }

    void SetLayout(std::span<const Source> sources) {
        u32 offset = 0;
        layout_size = u32(sources.size());
        for (u32 a = 0; a < layout_size; ++a) {
            layout[a] = {sources[a].format, sources[a].bytes, sources[a].location, offset};
            offset += (sources[a].bytes + 3) & ~3u;
        }
        stride = std::bit_ceil(std::max(offset, 4u));
    }

    template <u32 Bytes>
    static void CopyFixed(u8* target, u32 target_stride, const u8* source, u32 source_stride, u32 count) {
        for (u32 i = 0; i < count; ++i) {
            std::memcpy(target, source, Bytes);
            target += target_stride;
            source += source_stride;
        }
    }

    void CopyElements(u8* target, const Source& source, u64 begin, u32 count) const {
        const u8* from = source.data + begin * source.stride;
        switch (source.bytes) {
        case 4: return CopyFixed<4>(target, stride, from, source.stride, count);
        case 8: return CopyFixed<8>(target, stride, from, source.stride, count);
        case 12: return CopyFixed<12>(target, stride, from, source.stride, count);
        case 16: return CopyFixed<16>(target, stride, from, source.stride, count);
        default:
            for (u32 i = 0; i < count; ++i) {
                std::memcpy(target + size_t(i) * stride, from + size_t(i) * source.stride, source.bytes);
            }
        }
    }

    std::array<Attribute, MaxAttributes> layout{};
    u32 layout_size{};
    u32 stride{};
    u32 vertex_count{};
    u32 draw_count{};
    std::vector<u8> vertices;
    std::vector<u32> indices;
};

} // namespace OpenGL
