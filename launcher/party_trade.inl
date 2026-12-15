// Format 11 multi-item trade: durable ticket, validation, compose/confirm.
// Included after party_store.inl (reuses its file helpers) and before
// party_exchange.inl (the Link state machine drives this). Tickets
// live in party11/; legacy party09/ folders are deletable leftovers.
#include "trade_core.h"
#include "trade_sig.h"
#include <dirent.h>
namespace dcp::online {
namespace pg {
using namespace dcp::trade;

std::string base11(){return std::string(nx_platform_root())+"/party11/";}
std::string history11(uint64_t id){return std::string(nx_platform_root())+"/party11_done_"+std::to_string(id);}

struct Ticket11 {
    uint64_t magic=0x50475431310001ULL, self=0, peer=0, room=0, id=0;
    uint32_t round=0;
    uint8_t my_count=0, peer_count=0, slot=0, flags=0; // flags: 1=my signed, 2=peer signed
    uint32_t my_gold=0, peer_gold=0, gold_before=0, gold_after=0;
    Position out_pos[kMaxItems]{};
    Position dest_pos[kMaxItems]{};
    TradeItem out_items[kMaxItems]{};
    TradeItem in_items[kMaxItems]{};
    Hash my_hash{}, peer_hash{}, combined{};
    std::array<uint8_t,kCharIdentityBytes> who{};
};
inline Proposal proposal_of(const TradeItem* items,uint8_t count,uint32_t gold){
    Proposal p;p.count=count;p.gold=gold;
    for(int i=0;i<count&&i<kMaxItems;i++)p.items[i]=items[i];
    return p;
}
inline uint32_t slot_gold(const Bytes& b,int slot){
    if(slot<0||slot>2||b.size()!=kSaveFileSize)return 0;
    return dcgift::load32(b.data()+slot*kDataSlotStride+kDataSlotGoldOffset);
}
inline int warehouse_free(const Inventory& inv,int data){
    int n=0;
    for(const auto& b:inv.bags)if(b.character==16&&b.data==data)
        for(int j=0;j<10;j++)if(free_for_review(b,j))n++;
    return n;
}
// Choose the first free warehouse cells of the active DATA, skipping any
// cell the outgoing side is about to clear (no overlap, ever).
inline bool choose_dest(const Inventory& inv,Ticket11& t){
    int found=0;
    for(const auto& b:inv.bags){
        if(b.character!=16||b.data!=t.slot)continue;
        for(int j=0;j<10&&found<t.peer_count;j++){
            if(!free_for_review(b,j))continue;
            Position p{b.data,16,b.bag,j};
            bool clash=false;
            for(int i=0;i<t.my_count;i++)if(t.out_pos[i]==p)clash=true;
            if(clash)continue;
            t.dest_pos[found++]=p;
        }
        if(found>=t.peer_count)break;
    }
    return found>=t.peer_count;
}
inline bool validate11(Ticket11& t,const Bytes& b,bool enrolling,std::string* why=nullptr){
    auto fail=[&](const char* m){if(why)*why=m;return false;};
    if(!t.self||!t.peer||t.self==t.peer||!t.id||!t.room||t.slot>2)return fail("V01 거래 식별 정보 오류");
    if(t.my_count>kMaxItems||t.peer_count>kMaxItems)return fail("V01 제안 개수 오류");
    if(b.size()!=kSaveFileSize)return fail("V02 세이브 파일 크기 오류");
    if(b[0x20eb14]!=t.slot)return fail("V02 현재 DATA 불일치");
    Proposal mine=proposal_of(t.out_items,t.my_count,t.my_gold);
    Proposal theirs=proposal_of(t.in_items,t.peer_count,t.peer_gold);
    if(mine.empty()&&theirs.empty())return fail("V03 양쪽 제안이 비어 있음");
    if(!proposal_basic_ok(mine,t.flags&1)||!proposal_basic_ok(theirs,t.flags&2))return fail("V04 제안 장비 상태 오류");
    if(proposal_has_abnormal(mine)&&!(t.flags&1))return fail("V04 내 비정상 아이템 서명 없음");
    if(proposal_has_abnormal(theirs)&&!(t.flags&2))return fail("V04 상대 비정상 아이템 서명 없음");
    if(proposal_hash(mine)!=t.my_hash||proposal_hash(theirs)!=t.peer_hash)return fail("V05 제안 해시 불일치");
    if(combined_hash(t.room,t.self,t.my_hash,t.peer,t.peer_hash,t.id)!=t.combined)return fail("V06 통합 해시 불일치");
    if(t.gold_before!=slot_gold(b,t.slot))return fail("V07 골드 잔액 불일치");
    if(!gold_ok(t.gold_before,t.my_gold,t.peer_gold))return fail("V08 골드 범위 오류");
    if(t.gold_after!=t.gold_before-t.my_gold+t.peer_gold)return fail("V08 골드 계산 오류");
    auto inv=DecodeSavedBags(b);
    if(!inv.loaded)return fail("V09 인벤토리 판독 실패");
    // Identity anchor: first actual character of the active DATA.
    size_t off=0;
    for(const auto& anchor:inv.bags)if(anchor.data==t.slot&&anchor.character<16){
        off=character({anchor.data,anchor.character,0,0});break;
    }
    if(!off)return fail("V10 캐릭터 확인 실패");
    if(enrolling)std::copy_n(&b[off+kCharIdentity],t.who.size(),t.who.begin());
    if(!std::equal(t.who.begin(),t.who.end(),b.begin()+off+kCharIdentity))return fail("V10 캐릭터 불일치");
    for(int i=0;i<t.my_count;i++){
        const auto* bag=lookup(inv,t.out_pos[i]);
        if(!bag||!offer_mode_trade(*bag,t.out_pos[i].cell,t.flags&1))return fail("V11 보낼 장비 상태 변경");
        if(t.out_items[i].source!=bag->klass)return fail("V11 보낼 장비 종류 불일치");
        if(!same(bag->rows[t.out_pos[i].cell].record,t.out_items[i].record))return fail("V11 보낼 장비 내용 변경");
        for(int j=0;j<i;j++)if(t.out_pos[j]==t.out_pos[i])return fail("V11 같은 칸 중복");
    }
    for(int i=0;i<t.peer_count;i++){
        const auto* bag=lookup(inv,t.dest_pos[i]);
        if(!bag||t.dest_pos[i].character!=16||t.dest_pos[i].data!=t.slot)return fail("V12 창고 칸 오류");
        if(!free_for_review(*bag,t.dest_pos[i].cell))return fail("V12 창고 빈칸이 채워짐");
        if(dcgift::load32(&b[at(t.dest_pos[i])+64])!=0x20000000u)return fail("V12 창고 빈칸 상태 오류");
        for(int j=0;j<i;j++)if(t.dest_pos[j]==t.dest_pos[i])return fail("V12 창고 칸 중복");
        for(int j=0;j<t.my_count;j++)if(t.out_pos[j]==t.dest_pos[i])return fail("V12 보낼 칸과 겹침");
    }
    return true;
}
inline Bytes seal11(const Ticket11& t){
    Bytes b(sizeof t);std::memcpy(b.data(),&t,b.size());
    auto h=net::sha256(b.data(),b.size());b.insert(b.end(),h.begin(),h.end());return b;
}
inline bool load11(Ticket11& t,std::string dir=base11()){
    auto b=readfile(dir+"ticket");
    if(b.size()!=sizeof t+32)return false;
    std::memcpy(&t,b.data(),sizeof t);
    return t.magic==Ticket11{}.magic&&t.id&&b==seal11(t);
}
// Markers are per-trade-id: a stale marker/backup from an earlier
// failed attempt in the same party11/ folder must not poison the next
// trade (publish() refuses to overwrite differing content).
inline std::string marker11(const Ticket11& t,const char* name){
    return base11()+name+"_"+std::to_string(t.id);
}
inline bool marked11(const Ticket11& t,const char* name){
    return readfile(marker11(t,name))==seal11(t)||
           readfile(base11()+name)==seal11(t); // legacy fixed name
}
inline bool mark11(const Ticket11& t,const char* name){
    return publish(marker11(t,name),seal11(t));
}
inline bool record11(Ticket11& t,uint32_t revision,std::string* why=nullptr){
    auto fail=[&](const char* m){if(why)*why=m;return false;};
    auto saved=readfile(file());
    if(saved.size()!=kSaveFileSize)return fail("R01 세이브 파일 읽기 실패");
    if(dcgift::load32(saved.data())!=revision)return fail("R01 세이브 개정 변경");
    if(exists(history11(t.id)))return fail("R02 이미 끝난 거래 기록 존재");
    if(!validate11(t,saved,true,why))return false;
    auto dir=base11();dir.pop_back();mkdir(dir.c_str(),0700);
    if(!publish(base11()+"reserved_"+std::to_string(t.id)+".dat",saved))
        return fail("R03 예약본 기록 실패 · SD 확인");
    if(!publish(base11()+"intent11_"+std::to_string(t.id),seal11(t)))
        return fail("R04 거래 의도 기록 실패 · SD 확인");
    if(readfile(file())!=saved)return fail("R05 기록 중 세이브 변경");
    if(!publish(base11()+"ticket",seal11(t)))
        return fail("R06 거래 기록 파일 실패 · SD 확인");
    return true;
}
inline Bytes compose11(Ticket11& t,const Bytes& old,std::string* why=nullptr){
    if(!validate11(t,old,false,why))return {};
    auto expected=old;
    for(int i=0;i<t.my_count;i++){
        auto e=empty();
        std::copy(e.begin(),e.end(),expected.begin()+at(t.out_pos[i]));
    }
    for(int i=0;i<t.peer_count;i++)
        std::copy(t.in_items[i].record.begin(),t.in_items[i].record.end(),
                  expected.begin()+at(t.dest_pos[i]));
    size_t goff=size_t(t.slot)*kDataSlotStride+kDataSlotGoldOffset;
    for(int i=0;i<4;i++)expected[goff+i]=uint8_t(t.gold_after>>(8*i));
    auto mod=SaveModel::FromBytes(old);
    std::copy(expected.begin(),expected.end(),mod.bytes().begin());
    auto out=mod.Serialize();
    if(out.size()!=expected.size()||
       !std::equal(expected.begin()+4,expected.end(),out.begin()+4)){
        if(why)*why="C01 세이브 재구성 불일치";return {};}
    auto inv=DecodeSavedBags(out);
    if(!inv.loaded||slot_gold(out,t.slot)!=t.gold_after){
        if(why)*why="C02 반영 후 골드 불일치";return {};}
    for(int i=0;i<t.peer_count;i++){
        const auto* bag=lookup(inv,t.dest_pos[i]);
        if(!bag||!same(bag->rows[t.dest_pos[i].cell].record,t.in_items[i].record))return {};
    }
    for(int i=0;i<t.my_count;i++){
        const auto* bag=lookup(inv,t.out_pos[i]);
        if(!bag||!free_for_review(*bag,t.out_pos[i].cell))return {};
    }
    return out;
}
inline bool confirmed11(Ticket11& t,const Bytes& old,const Bytes& actual){
    if(actual.size()!=kSaveFileSize||old.size()!=actual.size()||
       actual[0x20eb14]!=old[0x20eb14]||!SaveModel::FromBytes(actual).valid())return false;
    auto expected=compose11(t,old);
    if(expected.empty())return false;
    for(int i=0;i<3;i++)
        if(gift_inventory_hash(actual.data(),i)!=gift_inventory_hash(expected.data(),i))return false;
    return slot_gold(actual,t.slot)==t.gold_after;
}
// Automatic cleanup of old trade records so party11_done_*/aborted_*
// folders (each holding save-sized reserved/backup copies) do not
// accumulate forever. Selection rules live in trade_core.h
// (records_to_prune): newest few done/aborted folders stay, the
// protected/active trade always stays, and the active party11/
// ticket + its reserved backup are never touched. Kept done folders
// are slimmed to just their ticket (all ack re-adoption needs).
// Best-effort and silent: any IO error simply leaves files behind.
inline bool remove_record_tree(const std::string& path,int depth=0){
    struct stat st;
    if(lstat(path.c_str(),&st)!=0)return false;
    if(!S_ISDIR(st.st_mode))return std::remove(path.c_str())==0;
    if(depth>2)return false;
    bool ok=true;
    if(DIR* d=opendir(path.c_str())){
        while(auto* e=readdir(d)){
            std::string name=e->d_name;
            if(name=="."||name=="..")continue;
            if(!remove_record_tree(path+"/"+name,depth+1))ok=false;
        }
        closedir(d);
    }
    return rmdir(path.c_str())==0&&ok;
}
inline void prune11(uint64_t protected_id=0){
    std::string root=nx_platform_root();
    // The unfinished trade in party11/, if any, is always protected.
    uint64_t active_id=0;
    Ticket11 active{};
    if(exists(base11()+"ticket")&&load11(active))active_id=active.id;
    if(active_id)protected_id=active_id;
    std::vector<RecordEntry> entries;
    if(DIR* d=opendir(root.c_str())){
        while(auto* e=readdir(d)){
            std::string name=e->d_name;
            if(record_kind(name,nullptr)==RecordKind::Other)continue;
            struct stat st;
            if(stat((root+"/"+name).c_str(),&st)!=0)continue;
            entries.push_back({name,int64_t(st.st_mtime),S_ISDIR(st.st_mode)!=0});
        }
        closedir(d);
    }
    for(auto& name:records_to_prune(entries,protected_id))
        remove_record_tree(root+"/"+name);
    // Slim kept done folders to their ticket; drop stale other-trade
    // files from the active folder. Regular files only here.
    auto slim=[&](const std::string& dir,bool done_folder){
        DIR* d=opendir(dir.c_str());if(!d)return;
        std::vector<std::string> names;
        while(auto* e=readdir(d))names.push_back(e->d_name);
        closedir(d);
        for(auto& name:names){
            if(name=="."||name=="..")continue;
            bool drop=done_folder?done_record_junk_file(name)
                                 :active_record_stale_file(name,active_id);
            if(!drop)continue;
            struct stat st;
            std::string path=dir+"/"+name;
            if(lstat(path.c_str(),&st)==0&&!S_ISDIR(st.st_mode))
                std::remove(path.c_str());
        }
    };
    for(auto& e:entries){
        uint64_t id=0;
        if(e.is_dir&&record_kind(e.name,&id)==RecordKind::Done)
            slim(root+"/"+e.name,true);
    }
    if(active_id)slim(base11(),false);
}
// Boot: never replace the save file for format 11. Only recognise an
// already-applied swap; anything else waits for the live menu flow.
inline bool boot11(){
    prune11();
    Ticket11 t{};
    if(!exists(base11()+"ticket"))return true;
    if(!load11(t))return exists(file());
    if(marked11(t,"applied"))return true;
    if(marked11(t,"live11")){
        auto old=readfile(base11()+"reserved_"+std::to_string(t.id)+".dat");
        auto now=readfile(file());
        if(confirmed11(t,old,now))mark11(t,"applied");
    }
    return exists(file());
}
inline bool trade_resuming(){
    Ticket11 t{};
    return exists(base11()+"ticket")&&
           (!load11(t)||!marked11(t,"applied")||!marked11(t,"ack"));
}
// Developer signing key, if the user placed one in the runtime folder.
inline Bytes dev_key_bytes(){
    for(const char* name:{"/dev_trade_key.pem","/dev_trade_key.der"}){
        auto b=readfile(std::string(nx_platform_root())+name);
        if(!b.empty())return b;
    }
    return {};
}
inline Json trade_item_json(const TradeItem& it){
    Json v;
    auto row=dcgift::DisplayRow(it.record.data());
    auto f=dcgift::load32(it.record.data()+64);
    v.set("item",int(f&0x1ffffffu));
    v.set("name",row.name.empty()?std::string("판독 불가"):dcgift::DisplayName(row));
    v.set("grade",int(it.record[83]<6?it.record[83]:5));
    v.set("level",int(row.level));
    v.set("count",int((f&dcgift::kItemEffectCountMask)>>25));
    v.set("current",int(dcgift::load32(it.record.data()+68)));
    v.set("maximum",int(dcgift::load32(it.record.data()+72)));
    v.set("attack",int(it.record[80]));
    v.set("abnormal",abnormal_item(it.record));
    Json opts=Json::Array(),cols=Json::Array();
    for(auto& o:dcgift::OptionLines(it.record.data())){opts.push(o.text);cols.push(o.color);}
    v.set("options",opts);v.set("option_colors",cols);
    return v;
}
} // namespace pg
} // namespace dcp::online
