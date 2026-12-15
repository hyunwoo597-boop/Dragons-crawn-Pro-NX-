#pragma once
// Offline preview of last saved bags. No file writer and no network payload.
#include <array>
#include <span>
#include <string>
#include <vector>
#include "bag_preview.h"
namespace dcp::gift {
struct Bag {
    int data, character, bag;
    std::string label;
    dcgift::Rows rows;
    dcgift::PocketSlots pockets{};
    int klass=-1, level=0;
};
struct Inventory {
    bool loaded = false;
    std::string error;
    std::vector<Bag> bags;
    uint32_t revision=0;
    int active=-1;
    uint32_t gold=0; // active DATA gold, display/verification only for now
    int startPage(bool warehouse)const{
        if(!loaded||active<0||active>=3)return -1;
        for(int i=0;i<int(bags.size());i++)
            if(bags[i].data==active && (bags[i].character==16)==warehouse)return i;
        return -1;
    }
};
// Asian definition table. Restrict special armour unless the target
// already wears this definition or the source has the same class.
inline int family(int id){
    if(id<187||id>488)return -1;
    if(id<=348)return (id-187)/27;
    int n=6;
    for(int end:{374,390,402,410,413,421,424,432,434,442,444,452,455,463,466,474,476,484,488}){
        if(id<=end)return n;
        ++n;
    }
    return -1;
}
inline bool possible(int id,int src,int dst){
    if(src<0||src>=6||dst<0||dst>=6||id<187||id>488)return false;
    if(id<=348)return family(id)==dst && src==dst;
    if(id<=374)return src==0 && dst==0;
    return true;
}
inline bool fits(const Inventory& inv,const Bag& dest,int id,int src,int level){
    if(!inv.loaded||!possible(id,src,dest.klass)||level<1||dest.level<level)return false;
    if(src==dest.klass || (id>=375&&id<=390))return true;
    for(const auto& b:inv.bags){
        if(b.data!=dest.data||b.character!=dest.character||b.klass!=dest.klass)continue;
        for(const auto& row:b.rows)if(row.kind==dcgift::Kind::Worn){
            int worn=dcgift::load32(row.record.data()+64)&0x1ffffffu;
            if(id==worn || (id>=403 && family(id)%2==1 && family(worn)==family(id)))return true;
        }
    }
    return false;
}
Inventory Load();
Inventory BeginGift();
bool resuming();
Inventory VerifiedGift(int slot,uint64_t signature);
Inventory DecodeSavedBags(std::span<const uint8_t> buffer);
}

#include "gift_review.h"
