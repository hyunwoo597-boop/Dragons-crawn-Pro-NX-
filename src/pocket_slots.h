#pragma once
#include <cstddef>
#include <optional>
namespace dcgift {
// Set only from validated, character-local sources. Unknown is not skill level 0.
// 7 + level held for the four CUSA10209 snapshots. No unverified skill byte is used to unlock cells.
struct PocketSlots {
    std::optional<int> verified_capacity{};
    std::optional<int> verified_level{};
    bool operator==(const PocketSlots&) const = default;
    constexpr bool missing() const {return !verified_capacity && !verified_level;}
    constexpr int limit(bool last_resort=false) const {
        if(verified_capacity && (*verified_capacity<7 || *verified_capacity>10)) return 0;
        if(verified_level && (*verified_level<0 || *verified_level>3)) return 0;
        if(verified_capacity && verified_level && *verified_capacity!=7+*verified_level) return 0;
        if(verified_capacity) return *verified_capacity;
        if(verified_level) return 7+*verified_level;
        return last_resort?7:0;
    }
    constexpr bool available(std::size_t one_based,bool last_resort=false) const {
        return one_based>=1 && one_based<=std::size_t(limit(last_resort));
    }
};
}
