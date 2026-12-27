// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstring>
#ifdef __SWITCH__
extern "C" int nx_odin_fast;
extern "C" const char* nx_platform_root(void);
#endif
namespace OdinPerf {
// Odin Sphere on Switch, with or without the FIX04 fast paths (diagnostics).
inline bool Odin() {
#ifdef __SWITCH__
    static const bool odin = [] {
        const char* root = nx_platform_root();
        return root && std::strcmp(root, "sdmc:/switch/ps4nx/CUSA03873") == 0;
    }();
    return odin;
#else
    return false;
#endif
}
// Everything but Odin Sphere is Dragon's Crown Pro here.
inline bool DcpTitle() {
    return !Odin();
}
inline bool Active() {
#ifdef __SWITCH__
    return nx_odin_fast != 0;
#else
    return false;
#endif
}

// Program addresses are 256-byte aligned. Mix page and shader identity
// before indexing; the full descriptor and specialization are still checked.
inline std::uint64_t ShaderKey(std::uintptr_t vs, std::uintptr_t ps, std::uint64_t vh,
                               std::uint64_t ph, std::uint64_t expansion) {
    auto k = ((vs >> 8) * 0x9e3779b97f4a7c15ULL) ^ ((ps >> 8) * 0xd6e8feb86659fd93ULL)
             ^ vh ^ (ph * 0x94d049bb133111ebULL) ^ (expansion * 0xbf58476d1ce4e5b9ULL);
    k ^= k >> 32;
    k *= 0x9e3779b97f4a7c15ULL;
    return k ^ (k >> 38);
}
// Only touched by the single GL submission thread.
inline unsigned shader_queries{}, shader_hits{};
// Shader programs: built from GLSL (slow, the hitches) or loaded from the SD program cache.
inline unsigned programs_built{}, programs_loaded{};
inline double program_build_ms{}, program_worst_ms{};

// The original 1024 probes are retained exactly, including their jitter.
// For power-of-two allocations the jitter modulus is a bit mask.
inline bool Gather(unsigned char* out, const unsigned char* data, std::uint64_t size) {
    if (size < 32768 || (size & (size-1))) return false;
    const std::uint64_t span=size-32, mask=(size>>10)-1;
    for (std::uint64_t i=1;i<1024;i++) {
        const auto jitter=((i*0x9E3779B97F4A7C15ull)>>40)&mask;
        const std::uint64_t offset=((span*i>>10)+jitter)&~std::uint64_t(15);
        std::memcpy(out+(i+1)*32,data+(offset<span ? offset : span),32);
    }
    return true;
}

// 1920 -> 1280 nearest centres: take pixels 0,2 of every three.
// Unaligned input is legal. Constant copy widths let ARM64 inline the copies.
template<unsigned Bytes>
inline void Row(unsigned char* dst, const unsigned char* src) {
    for (unsigned i=0;i<640;++i) {
        std::memcpy(dst,src,Bytes);
        std::memcpy(dst+Bytes,src+2*Bytes,Bytes);
        dst+=2*Bytes;
        src+=3*Bytes;
    }
}
inline void Reduce(unsigned char* dst, const unsigned char* src, unsigned bytes) {
    switch(bytes) {
    case 1: Row<1>(dst,src); break;
    case 2: Row<2>(dst,src); break;
    case 4: Row<4>(dst,src); break;
    case 8: Row<8>(dst,src); break;
    case 16: Row<16>(dst,src); break;
    default:
        for(unsigned x=0;x<1280;x++)
            std::memcpy(dst+x*bytes,src+((3*x+1)/2)*bytes,bytes);
    }
}
} // namespace OdinPerf
