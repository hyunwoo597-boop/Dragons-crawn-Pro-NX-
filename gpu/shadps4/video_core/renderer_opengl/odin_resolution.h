// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstring>
namespace OdinResolution {
// Set once on the GPU thread before the first guest shader or allocation.
// Menu changes affect the next process, never live textures or programs.
inline bool enabled = false;
inline bool Requested(const char* root, bool dcp, const char* mode) {
    return !dcp && root && std::strcmp(root, "sdmc:/switch/ps4nx/CUSA03873") == 0 &&
           !(mode && std::strcmp(mode, "1080p") == 0); // 720p unless 1080p was chosen
}
constexpr int Edge(int x) { return (x * 2 + (x < 0 ? -1 : 1)) / 3; }
constexpr bool FullSize(unsigned w, unsigned h) {
    return w == 1920 && (h == 1080 || h == 1088);
}
constexpr unsigned SourcePixel(unsigned i) { return (3 * i + 1) / 2; }
} // namespace OdinResolution
