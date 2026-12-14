#pragma once
// Local, read-only preview from an owned 840-byte copy. Never accepts game addresses,
// writes a save, queues a transfer or sends a message. No live adapter is installed.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>
#include "dcp_cheats.h"
#include "preview_db.h"
#include "pocket_slots.h"
namespace dcgift {
using namespace dcp::cheats;
static_assert(kBagItemSize==84 && kEquipmentSlotLimit==10);
struct ViewContext {
    bool verified_build=false, private_test=false, local_owner=false;
    bool stables=false, two_humans=false, both_opted_in=false, same_room=false;
    bool idle=false, fresh=false;
    uint64_t session=0, membership_epoch=0, character=0, bag=0, revision=0;
    PocketSlots receiver_slots{};
    bool operator==(const ViewContext&) const=default;
    bool ready() const {
        return verified_build && private_test && local_owner && stables && two_humans &&
            both_opted_in && same_room && idle && fresh && session && membership_epoch && character && bag && revision;
    }
};
enum class Kind { Unknown, Empty, Skill, Worn, Unworn };
struct Row {
    bool operator==(const Row&) const=default;
    Kind kind=Kind::Unknown;
    std::string_view name{};
    unsigned level=0, count=0;
    char grade='?';
    uint32_t current=0, maximum=0;
    // Local only. Pin the exact record, including options and opaque bytes.
    // Never serialize this UI object or use record equality as an item ID.
    std::array<uint8_t, kBagItemSize> record{};
};
inline uint32_t load32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;
}
inline Row Inspect(const uint8_t* p) {
    const auto f=load32(p+kItemFlagsOffset);
    const unsigned id=f&0x1ffffffu,n=(f&kItemEffectCountMask)>>25;
    // Empty cells on the tested Asian save carry bit 29, even in locked positions.
    // Treat padding as opaque. Whether a cell is usable is decided independently.
    if(f==0x20000000u && p[83]==0xff && !load32(p+68) && !load32(p+72)){
        for(unsigned i=0;i<8;++i) if((load32(p+8*i)&0xffffu)!=0xffffu)return {};
        return {Kind::Empty};
    }
    if(f==0){
        for(unsigned j=0;j<kBagItemSize;++j) if(p[j])return {};
        return {Kind::Empty};
    }
    if(n>8) return {};
    if(IsSkillItem(f,load32(p)&0xffffu)) return {Kind::Skill};
    // Observed worn gear can carry bits 29 and 31. Allow it for display only.
    // Do not infer that clearing the worn bit makes a record transferable.
    if(id<187 || id>488 || p[83]>=6) return {};
    // The CUSA10209 Light Stick moved from storage into an open bag cell
    // with bit 29 set. Bit 31 on an unworn record remains unverified.
    if((f&0x80000000u) && !(f&kItemEquippedFlag)) return {};
    const auto cur=load32(p+kItemDurabilityOffset), mx=load32(p+kItemMaxDurabilityOffset);
    if(cur>mx || mx>0x7fffffffu) return {};
    if(!(f&kItemEquippedFlag) && ((f&0xe0000000u)!=0x20000000u || !mx || !cur ||
       mx>10000000 || p[76]!=0 || p[77]!=1 || p[79]>5 || p[82]!=255)) return {};
    for(unsigned i=0;i<8;++i) {
        const auto option=load32(p+8*i)&0xffffu;
        if(i>=n) { if(option!=0xffffu) return {}; continue; }
        if(option>=known.size() || !known[option]) return {};
        const auto bits=load32(p+8*i+4);
        float strength;
        static_assert(sizeof(strength)==sizeof(bits));
        std::memcpy(&strength,&bits,sizeof(bits));
        if(!std::isfinite(strength) || std::abs(strength)>1000000.f) return {};
    }
    Row row{(f&kItemEquippedFlag)?Kind::Worn:Kind::Unworn,
            names[id-187],unsigned(p[78])+1,n,"SABCDE"[p[83]],cur,mx};
    std::memcpy(row.record.data(),p,row.record.size());
    return row;
}
using Rows=std::array<Row,kEquipmentSlotLimit>;
inline std::optional<Rows> Preview(const ViewContext& before,const ViewContext& after,
                                   const uint8_t* copy,size_t size) {
    if(!before.ready() || before!=after || !copy || size!=kEquipmentSlotLimit*kBagItemSize) return {};
    Rows rows{};
    for(size_t i=0;i<rows.size();++i) rows[i]=Inspect(copy+i*kBagItemSize);
    return rows;
}
}
