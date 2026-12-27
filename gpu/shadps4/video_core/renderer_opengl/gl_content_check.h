// SPDX-License-Identifier: GPL-2.0-or-later
// PS4NX: seeing whether the game put another picture in a big texture's memory, when memory cannot be write protected (the
// Switch). 1024 small windows spread over it are looked at, and now and then all of it. In a fight about 50 atlases, 230 MiB,
// are on screen: looking at all windows of all of them every frame and at a whole 16 MiB atlas at a time cost 3.5 ms a frame,
// with peaks. A texture that is on screen frame after frame has a quarter of its windows looked at each frame (all of them
// every four frames), and once it stayed the same for a while its whole content is looked at in pieces.
#pragma once

#include <algorithm>
#include <cstring>
#include <vector>
#include <xxhash.h>
#include "common/types.h"

namespace OpenGL {

struct ContentCheck {
    static constexpr u64 Windows = 1024;
    static constexpr u64 Window = 32;
    static constexpr u32 Parts = 4;
    static constexpr u64 Piece = 512 * 1024;
    static constexpr u64 PieceCycle = 256; ///< frames in which every piece of a texture has its turn

    u64 sampled{};      ///< hash of all windows, when parts[] was taken with it
    u64 parts[Parts]{};
    bool has_parts{};
    std::vector<u64> pieces;
    u32 next_piece{};
    u64 piece_frame{};

    /// Window 0 is the start, window 1 the end, window i + 1 the i-th of the spread ones (even spacing plus a fixed jitter,
    /// so they do not all land on the same column of a tiled image).
    static u64 Offset(u64 window, u64 size) {
        const u64 span = size - Window;
        if (window < 2) return window ? span : 0;
        const u64 i = window - 1;
        const u64 jitter = ((i * 0x9E3779B97F4A7C15ull) >> 40) % (span / Windows + 1);
        return std::min((span * i / Windows + jitter) & ~u64(15), span);
    }

    static u64 HashPart(const u8* data, u64 size, u32 part) {
        alignas(16) u8 gathered[(Windows / Parts + 1) * Window];
        const u64 span = size - Window, step = span / Windows + 1;
        // Same places as Offset; a power of two, as nearly all sizes give, needs no division.
        const bool mask = (step & (step - 1)) == 0;
        u64 used = 0;
        for (u64 w = part; w <= Windows; w += Parts) {
            u64 at = w ? span : 0;
            if (w >= 2) {
                const u64 i = w - 1, spread = (i * 0x9E3779B97F4A7C15ull) >> 40;
                at = std::min((((span * i) >> 10) + (mask ? spread & (step - 1) : spread % step)) & ~u64(15), span);
            }
            std::memcpy(gathered + used, data + at, Window);
            used += Window;
        }
        return XXH3_64bits_withSeed(gathered, used, size);
    }

    /// From the windows a full look gathered (window order), so the parts belong to exactly that content.
    void TakeParts(const u8* gathered, u64 size, u64 hash) {
        for (u32 part = 0; part < Parts; ++part) {
            alignas(16) u8 own[(Windows / Parts + 1) * Window];
            u64 used = 0;
            for (u64 w = part; w <= Windows; w += Parts, used += Window) std::memcpy(own + used, gathered + w * Window, Window);
            parts[part] = XXH3_64bits_withSeed(own, used, size);
        }
        sampled = hash;
        has_parts = true;
    }

    /// This frame's quarter is as it was.
    [[nodiscard]] bool PartUnchanged(const u8* data, u64 size, u64 frame) const {
        const u32 part = u32(frame) % Parts;
        return HashPart(data, size, part) == parts[part];
    }

    static u64 PieceHash(const u8* data, u64 size, u32 piece) {
        const u64 at = u64(piece) * Piece;
        return XXH3_64bits(data + at, std::min(Piece, size - at));
    }
    void TakePieces(const u8* data, u64 size, u64 frame) {
        pieces.resize(size_t((size + Piece - 1) / Piece));
        for (u32 i = 0; i < pieces.size(); ++i) pieces[i] = PieceHash(data, size, i);
        next_piece = 0;
        piece_frame = frame;
    }
    [[nodiscard]] bool PieceDue(u64 frame) const {
        return frame - piece_frame >= std::max<u64>(PieceCycle / pieces.size(), 1);
    }
    /// Looks at the piece whose turn it is.
    bool NextPieceUnchanged(const u8* data, u64 size, u64 frame) {
        const u32 piece = next_piece;
        next_piece = piece + 1 < pieces.size() ? piece + 1 : 0;
        piece_frame = frame;
        return PieceHash(data, size, piece) == pieces[piece];
    }
};

} // namespace OpenGL
