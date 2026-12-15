// Read-only CUSA10209 saved bag preview. Never select a backup by timestamp.
#include "../src/gift_items.h"
#include "save_data.h"
#include "nx/nx_platform.h"
#include <filesystem>
#include <fstream>

namespace dcp::gift {
Inventory Load() {
    namespace fs=std::filesystem;
    const char* root=nx_platform_root();
    if(!root || !*root) return {false,"저장 경로를 확인할 수 없습니다.",{}};
    auto path=fs::path(root);
    std::error_code ec;
    for(auto part:{"user","savedata","1","CUSA10209","SAVEDATA00","SAVE0.DAT"}){
        path/=part;
#ifdef __SWITCH__
        auto info=fs::status(path,ec);
#else
        auto info=fs::symlink_status(path,ec);
#endif
        if(ec || !fs::exists(info) || fs::is_symlink(info)) return {false,"본편 세이브가 없습니다.",{}};
    }
    if(!fs::is_regular_file(path,ec) || fs::file_size(path,ec)!=kSaveFileSize || ec)
        return {false,"세이브 크기를 확인하세요.",{}};
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> buffer(kSaveFileSize);
    if(!in.read(reinterpret_cast<char*>(buffer.data()),kSaveFileSize) || in.peek()!=std::char_traits<char>::eof() || in.bad())
        return {false,"세이브를 다시 읽어 주세요.",{}};
    return DecodeSavedBags(buffer);
}
Inventory DecodeSavedBags(std::span<const uint8_t> buffer) {
    const auto model=SaveModel::FromBytes(buffer);
    if(!model.valid()) return {false,"세이브 검사 실패 · 목록을 열 수 없습니다.",{}};
    const auto data=model.bytes();
    constexpr size_t first=0x248, stride=0x354, count=9, width=dcp::cheats::kBagItemSize;
    static_assert(first+kCharacterOffset==0xA648 && width*10+12==stride && first+stride*count<=kCharacterStride);
    Inventory result;
    result.active=data[0x20eb14];
    if(result.active>=0 && result.active<3 && model.Slot(result.active))
        result.gold=model.Slot(result.active)->gold;
    for(int s=0;s<int(kDataSlotCount);++s){
        const auto* view=model.Slot(s);
        if(!view) continue;
        for(const auto& c:view->characters){
            if(!c.present || data[c.record_offset+kCharClass]>=6) continue;
            const auto number=std::to_string(c.slot+1);
            auto person="DATA "+std::to_string(s+1)+" · 캐릭터 "+number;
            if(!c.name.empty() && c.name.find_first_not_of(" abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos)
                person+=" "+c.name;
            person+=" Lv."+std::to_string(SaveModel::DisplayedLevel(c.level_stored));
            // Read the observed capacity in the 12-byte trailer of each saved bag.
            // CUSA10209 LV0..3: nine agreeing values per character, independent of occupied cells.
            const size_t start0=c.record_offset+first;
            if(start0+count*stride>data.size()) return {false,"가방 범위 오류",{}};
            const int cap=data[start0+stride-2];
            bool consistent=cap>=7 && cap<=10;
            for(size_t j=0;j<count;j++){
                const size_t tail=start0+(j+1)*stride-2;
                if(data[tail]!=cap || data[tail+1]!=0xff) consistent=false;
            }
            for(int b=0;b<int(count);++b){
                Bag bag{s,c.slot,b,person+" · 가방 "+std::to_string(b+1),{}};
                bag.klass=data[c.record_offset+kCharClass];
                bag.level=SaveModel::DisplayedLevel(c.level_stored);
                static const char* classes[]={"파이터","아마존","엘프","드워프","소서리스","위저드"};
                bag.label=std::string(classes[bag.klass])+" · "+bag.label;
                if(consistent)bag.pockets.verified_capacity=cap;
                const size_t start=c.record_offset+first+stride*b;
                if(start+stride>data.size()) return {false,"가방 범위 오류",{}};
                for(size_t j=0;j<bag.rows.size();++j)
                    bag.rows[j]=dcgift::DisplayRow(data.data()+start+width*j);
                result.bags.push_back(std::move(bag));
            }
        }
    }
    // One shared warehouse per populated DATA, independent of the active character.
    for(int s=0;s<int(kDataSlotCount);++s){
        bool populated=false;
        for(auto& bag:result.bags)if(bag.data==s && bag.character<16){populated=true;break;}
        if(!populated)continue;
        for(int page=0;page<50;++page){
            Bag b{s,16,page,"DATA "+std::to_string(s+1)+" · 창고 "+std::to_string(page+1)+" / 50",{}};
            b.klass=6;b.pockets.verified_capacity=10;
            for(int i=0;i<10;++i){
                const auto* p=data.data()+s*kDataSlotStride+0xc0+(page*10+i)*84;
                auto r=dcgift::DisplayRow(p);
                if(r.kind==dcgift::Kind::Empty && dcgift::load32(p+64)!=0x20000000u)r={};
                b.rows[i]=r;
            }
            result.bags.push_back(std::move(b));
        }
    }
    if(result.bags.empty()) return {false,"저장된 캐릭터가 없습니다.",{}};
    result.revision=dcgift::load32(data.data()); // CRC for local stale-view detection only
    result.loaded=true;
    return result;
}
}
#include <chrono>
#include <algorithm>
#include "party_store.inl"
#include "party_trade.inl"
#include "party_exchange.inl"
