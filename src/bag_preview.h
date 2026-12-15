#pragma once
// Local, read-only preview from an owned 840-byte copy. Never accepts game addresses,
// writes a save, queues a transfer or sends a message. No live adapter is installed.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "dcp_cheats.h"
#include "preview_db.h"
#include "option_db.h"
#include "prefix_db.h"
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
    if(id<187 || id>488 || p[83]>=6) return {};
    // Bit31 is the starter-equipment marker set by the game itself at
    // character creation (docs/비트31-조사.md). Starter gear sells for
    // 0 and is not a legitimate trade item, so unworn bit31 records
    // are hard-blocked structurally (signature cannot override).
    if((f&0x80000000u) && !(f&kItemEquippedFlag)) return {};
    const auto cur=load32(p+kItemDurabilityOffset), mx=load32(p+kItemMaxDurabilityOffset);
    if(cur>mx || mx>0x7fffffffu) return {};
    if(!(f&kItemEquippedFlag) && ((f&0x60000000u)!=0x20000000u || !mx || !cur ||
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
// Keep an unvalidated item visible, but never upgrade it to Unworn.
inline Row DisplayRow(const uint8_t* p){
    Row r=Inspect(p);
    if(r.kind!=Kind::Unknown)return r;
    const unsigned f=load32(p+64),id=f&0x1ffffffu;
    if(id<187 || id>488)return r;
    r.name=names[id-187];r.level=unsigned(p[78])+1;
    std::memcpy(r.record.data(),p,r.record.size());
    return r;
}
// Equipment display-name prefix, following the game's own rule
// (docs/접두사-조사.md): the first yellow-or-above option decides; if
// there is none, the highest-value option decides (ties: first).
// Tier = clamp(int(value/20),0,4). Display only; never feeds validation.
// Fixed-prefix gear (p[82]!=0xFF, e.g. chaos items) uses a separate
// in-game path we do not reproduce: fall back to the base name.
inline bool PrefixDecidingOption(unsigned id){
    return (id>=110&&id<=158)||(id>=295&&id<=346)||(id>=532&&id<=581)||
           (id>=644&&id<=694)||(id>=751&&id<=800)||(id>=876&&id<=926);
}
inline int PrefixTier(float v){
    if(!std::isfinite(v)||v<20.f)return 0;
    if(v>=80.f)return 4;
    return int(v/20.f);
}
inline std::string_view ItemPrefix(const uint8_t* p){
    if(p[82]!=255)return {};
    const unsigned n=std::min(8u,(load32(p+64)&kItemEffectCountMask)>>25);
    unsigned best=0xffffu;float best_value=0;
    for(unsigned i=0;i<n;++i){
        const unsigned id=load32(p+8*i)&0xffffu;
        if(id==0xffffu)continue;
        const auto bits=load32(p+8*i+4);
        float v;std::memcpy(&v,&bits,sizeof(v));
        if(!std::isfinite(v))v=0;
        if(PrefixDecidingOption(id)){
            return id<option_prefixes.size()
                ?option_prefixes[id][PrefixTier(v)]:std::string_view{};
        }
        if(best==0xffffu||v>best_value){best=id;best_value=v;}
    }
    if(best==0xffffu||best>=option_prefixes.size())return {};
    return option_prefixes[best][PrefixTier(best_value)];
}
inline std::string DisplayName(const Row& row){
    if(row.name.empty())return {};
    return std::string(ItemPrefix(row.record.data()))+std::string(row.name);
}
// Abnormal (비정상) criteria, per game-data investigation
// (docs/옵션강도-조사.md, docs/공격방어-조사.md) + user decision on
// colored options:
//  - option strength >200, negative, or non-integer (legit generation
//    is integer strength, base 5..100 plus bonus up to +100, cap 200)
//  - duplicate same option ID (generator removes picked options)
//  - green+purple options >2, or yellow+green+purple options >3
//  - option count > grade cap (S8/A7/B6/C5/D4/E4; level-independent)
//  - weapon (definition id <349): max attack p[81] > level cap table,
//    min attack p[80] > floor(max * grade ratio cap) (S100/A95/B85/
//    C85/D80/E75%), so 255/255 is legit only at S grade
//  - defense gear (id >=349): defense p[80] > common level cap table
//    (75 at Lv99; accessory 60 table not applied because the 75/60
//    split is by internal type, not reliably by id), or p[81] != 5
//  - item level byte p[78] > 98 (level above 99)
// White options are unlimited. Bit31 starter gear is not an
// abnormal/signature criterion: Inspect() hard-blocks it.
// Abnormal items need a developer signature to trade; structural
// checks (Inspect) still apply regardless of signature.
// Returns "" when normal, else a short Korean detail for the UI.
inline const char* AbnormalReason(const uint8_t* p){
    // Level cap tables read from the game generation tables
    // (weapon max attack / common defense cap, Lv1..99).
    static constexpr uint8_t kWeaponCap[99]={
        5,7,9,11,13,15,17,19,21,23,25,27,30,33,36,39,42,45,48,51,
        54,57,60,63,66,69,72,75,78,81,84,87,90,93,96,100,104,108,112,116,
        120,124,128,132,136,140,144,148,152,156,159,162,165,168,171,174,177,180,183,186,
        189,192,195,198,201,204,207,209,211,213,215,217,219,221,223,225,227,229,231,233,
        235,237,239,240,241,242,243,244,245,246,247,248,249,250,251,252,253,254,255};
    static constexpr uint8_t kDefenseCap[99]={
        7,7,8,9,10,11,12,13,13,14,15,16,17,18,19,20,21,21,22,23,
        24,25,26,27,28,28,29,30,31,32,32,33,34,35,36,36,37,38,39,40,
        41,41,41,42,43,44,45,46,46,47,48,49,50,50,51,52,53,54,54,55,
        56,56,57,58,58,59,60,60,61,62,62,63,64,64,65,65,66,66,66,67,
        67,67,68,69,69,69,70,70,70,71,71,72,72,72,73,73,74,74,75};
    static constexpr uint8_t kGradeOptionCap[6]={8,7,6,5,4,4};
    static constexpr uint8_t kGradeMinRatio[6]={100,95,85,85,80,75};
    const unsigned flags=load32(p+64);
    const unsigned item_id=flags&0x1ffffffu;
    const unsigned grade=p[83];
    if(p[78]>98)return "레벨 상한";
    if(grade<6&&((flags&kItemEffectCountMask)>>25)>kGradeOptionCap[grade])
        return "옵션 개수";
    if(item_id>=187&&item_id<=488&&grade<6){
        if(item_id<349){ // weapon
            if(p[81]>kWeaponCap[p[78]]||p[80]>p[81]||
               p[80]>unsigned(p[81])*kGradeMinRatio[grade]/100)
                return "공격 상한";
        }else{ // defense gear
            if(p[80]>kDefenseCap[p[78]]||p[81]!=5)
                return "방어 상한";
        }
    }
    const unsigned n=std::min(8u,(load32(p+64)&kItemEffectCountMask)>>25);
    unsigned ids[8];unsigned count=0;
    int yellow=0,green_purple=0;
    for(unsigned i=0;i<n;++i){
        const unsigned id=load32(p+8*i)&0xffffu;
        const auto bits=load32(p+8*i+4);
        float v;std::memcpy(&v,&bits,sizeof(v));
        if(std::isfinite(v)&&(v<0.f||v>200.f||
           std::abs(v-std::round(v))>0.0001f))
            return "강도 초과";
        if(id==0xffffu)continue;
        for(unsigned j=0;j<count;++j)
            if(ids[j]==id)return "옵션 중복";
        ids[count++]=id;
        if(id<option_specs.size()){
            const uint8_t color=option_specs[id].color;
            const unsigned level=unsigned(p[78])+1;
            // Colored options only come from level-gated generation
            // paths (docs/색상옵션-레벨-조사.md): green/purple and
            // elite-range yellow are Lv99-only, normal yellow Lv30+.
            if((color==2||color==3)&&level<=98)
                return "색상 옵션 레벨";
            if(color==1&&id>=532&&id<=978&&level<=98)
                return "색상 옵션 레벨";
            if(color==1&&id<532&&level<=29)
                return "색상 옵션 레벨";
            if(color==1)++yellow;
            else if(color==2||color==3)++green_purple;
        }
    }
    if(green_purple>2||yellow+green_purple>3)
        return "색상 옵션 개수";
    return "";
}
inline bool AbnormalItem(const uint8_t* p){
    return AbnormalReason(p)[0]!='\0';
}
inline const char* BlockReason(const Row& r){
    const auto* p=r.record.data();unsigned f=load32(p+64);
    if(r.name.empty())return "형식 확인 필요";
    if(f&kItemEquippedFlag)return "착용 표시";
    if(f&0x80000000u)return "생성초기장비";
    if(!(f&0x20000000u))return "상태 확인 F29";
    if(!load32(p+68)||load32(p+68)>load32(p+72)||load32(p+72)>10000000)return "내구도 확인";
    if(p[82]!=255)return "상태 확인 S82";
    if(p[76]!=0||p[77]!=1||p[79]>5||p[83]>=6)return "장비 정보 확인";
    // Split the option checks Inspect() lumps together, so one device
    // test names the exact failing field instead of a generic reason.
    const unsigned n=(f&kItemEffectCountMask)>>25;
    if(n>8)return "옵션 개수 확인";
    for(unsigned i=0;i<8;++i){
        const auto option=load32(p+8*i)&0xffffu;
        if(i>=n){ if(option!=0xffffu)return "미사용 옵션 칸 확인"; continue; }
        if(option>=known.size() || !known[option])return "알 수 없는 옵션";
        const auto bits=load32(p+8*i+4);
        float strength;
        static_assert(sizeof(strength)==sizeof(bits));
        std::memcpy(&strength,&bits,sizeof(bits));
        if(!std::isfinite(strength) || std::abs(strength)>1000000.f)return "옵션값 확인";
    }
    return "옵션 확인";
}
// One option slot rendered as the editor shows it: the stored strength
// (legit 0..200 integer) mapped through the spec's a/b/c curve
// into the %d of its Korean text. Display only; never feeds validation.
struct OptionLine { std::string text; int color=4; };
inline OptionLine OptionAt(const uint8_t* p,unsigned i){
    const unsigned id=load32(p+8*i)&0xffffu;
    if(id>=option_specs.size() || option_specs[id].text.empty())
        return {"알 수 없는 옵션 #"+std::to_string(id),4};
    const auto& s=option_specs[id];
    const auto bits=load32(p+8*i+4);
    float v; std::memcpy(&v,&bits,sizeof(v));
    if(!std::isfinite(v))v=0;
    const float lo=std::min(100.f,std::max(0.f,v));
    const float hi=std::max(0.f,std::min(200.f,v)-100.f);
    const int n=int(s.a+(s.b-s.a)*lo/100.f)+int(hi*(s.c-s.b)/100.f);
    std::string text(s.text);
    for(size_t at=0;(at=text.find("%d",at))!=std::string::npos;at+=2)
        text.replace(at,2,std::to_string(n));
    return {text,s.color};
}
inline std::vector<OptionLine> OptionLines(const uint8_t* p){
    std::vector<OptionLine> out;
    const unsigned n=(load32(p+64)&kItemEffectCountMask)>>25;
    for(unsigned i=0;i<n && i<8;++i)out.push_back(OptionAt(p,i));
    return out;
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
