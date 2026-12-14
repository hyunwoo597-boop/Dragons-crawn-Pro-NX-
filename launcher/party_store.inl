// Live transactions use the game saver. Only boot recovery replaces a file.
#include "party_gift.h"
#include "gift_autosave.h"
#include "net/crypto.h"
#include <cstdio>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
namespace dcp::online {
namespace pg {
using namespace dcp::gift;
using Cell=std::array<uint8_t,84>;
using Bytes=std::vector<uint8_t>;
using Body=net::PeerSocket::GiftBody;
using net::Json;
struct Ticket {
    uint64_t magic=0x50475430390001ULL, self=0, peer=0, id=0;
    uint8_t sender=0, klass=0, source=255;
    Position pos{};
    std::array<uint8_t,kCharIdentityBytes> who{};
    Cell item{};
};
std::string base(){return std::string(nx_platform_root())+"/party09/";}
std::string file(){return std::string(nx_platform_root())+"/user/savedata/1/CUSA10209/SAVEDATA00/SAVE0.DAT";}
bool exists(const std::string& p){struct stat st;return stat(p.c_str(),&st)==0;}
Bytes readfile(const std::string& p){
    std::ifstream f(p,std::ios::binary|std::ios::ate);if(!f)return {};
    auto n=f.tellg();if(n<=0 || n>std::streamoff(kSaveFileSize))return {};
    Bytes b(static_cast<size_t>(n));f.seekg(0);
    if(!f.read(reinterpret_cast<char*>(b.data()),n))return {};
    return b;
}
bool create(const std::string& p,const Bytes& b){
    int fd=open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);if(fd<0)return false;
    size_t done=0;
    while(done<b.size()){
        auto n=write(fd,b.data()+done,b.size()-done);if(n<=0)break;done+=n;
    }
    bool ok=done==b.size() && fsync(fd)==0;
    return close(fd)==0 && ok && readfile(p)==b;
}
bool publish(const std::string& dest,const Bytes& b){
    if(exists(dest))return readfile(dest)==b;
    auto tmp=dest+".temp";
    if(!create(tmp,b) && readfile(tmp)!=b)return false;
    return !exists(dest)&&!rename(tmp.c_str(),dest.c_str())&&readfile(dest)==b;
}
size_t character(Position p){return kDataSlotStride*p.data+kCharacterOffset+kCharacterStride*p.character;}
size_t at(Position p){
    if(p.character==16)return kDataSlotStride*p.data+0xc0+84*(10*p.bag+p.cell);
    return character(p)+0x248+852*p.bag+84*p.cell;}
bool eligible(const Cell& c){

    if(c[76]!=0 || c[77]!=1 || c[79]>5)return false;
    auto r=dcgift::Inspect(c.data());
    const auto f=dcgift::load32(c.data()+64);
    return r.kind==dcgift::Kind::Unworn && (f&0xe0000000u)==0x20000000u &&
           r.count<=8 && r.level<=256 &&
           r.current>0 && r.maximum<=10000000 && c[82]==255;
}
bool same(Cell a,Cell b){
    for(int i=0;i<64;i+=8){a[i+2]=b[i+2];a[i+3]=b[i+3];}
    return a==b;
}
bool validate(Ticket& t,const Bytes& b,bool enrolling){
    if(!t.pos.valid()||!eligible(t.item)||!t.peer||!t.self||t.self==t.peer||!t.id)return false;
    auto inv=DecodeSavedBags(b);
    const auto* bag=lookup(inv,t.pos);
    if(!bag || !bag->pockets.available(t.pos.cell+1))return false;
    size_t off=0;
    if(t.pos.character==16){
        // Anchor the selected DATA to its first actual character, never to a remote coordinate.
        for(const auto& anchor:inv.bags)if(anchor.data==t.pos.data&&anchor.character<16){
            off=character({anchor.data,anchor.character,0,0});break;
        }
        if(!off || t.source>6 || (t.sender && (t.source!=6||t.sender!=1)))return false;
        if(enrolling)t.klass=6;
        if(t.klass!=6)return false;
    }else{
        int id=dcgift::load32(t.item.data()+64)&0x1ffffffu;
        off=character(t.pos);
        if(!t.sender||t.source!=bag->klass||t.klass!=t.source||!possible(id,t.source,t.source))return false;
    }
    if(enrolling)std::copy_n(&b[off+kCharIdentity],t.who.size(),t.who.begin());
    if(!std::equal(t.who.begin(),t.who.end(),b.begin()+off+kCharIdentity))return false;
    if(t.sender)return t.sender==1&&offer_mode(*bag,t.pos.cell)&&same(bag->rows[t.pos.cell].record,t.item);
    return free_for_review(*bag,t.pos.cell)&&dcgift::load32(&b[at(t.pos)+64])==0x20000000;
}
Bytes seal(const Ticket& t){
    Bytes b(sizeof t);std::memcpy(b.data(),&t,b.size());
    auto h=net::sha256(b.data(),b.size());b.insert(b.end(),h.begin(),h.end());return b;
}
std::string history(uint64_t id){return std::string(nx_platform_root())+"/party09_done_"+std::to_string(id);}
bool load(Ticket& t, std::string dir=base()){
    auto b=readfile(dir+"ticket");
    if(b.size()!=sizeof t+32)return false;
    std::memcpy(&t,b.data(),sizeof t);
    return t.magic==Ticket{}.magic&&t.pos.valid()&&t.sender<=12&&eligible(t.item)&&b==seal(t);
}
bool record(Ticket& t,uint32_t revision){
    auto saved=readfile(file());
    if(saved.size()!=kSaveFileSize||dcgift::load32(saved.data())!=revision||exists(history(t.id))||!validate(t,saved,!t.sender))return false;
    auto dir=base();dir.pop_back();mkdir(dir.c_str(),0700);
    return publish(base()+"reserved_"+std::to_string(t.id)+".dat",saved) &&
           publish(base()+"intent10_"+std::to_string(t.id),seal(t)) && readfile(file())==saved && publish(base()+"ticket",seal(t));
}
bool marked(const Ticket& t,const char* name){return readfile(base()+name)==seal(t);}
bool mark(const Ticket& t,const char* name){return publish(base()+name,seal(t));}
// Only retire durable, completed transactions. Keep both pre-transfer copies.
bool retire(const Ticket& t){
    if(!marked(t,"applied") || !marked(t,t.sender?"ack":"released") || exists(history(t.id)))return false;
    auto dir=base();dir.pop_back();
    return rename(dir.c_str(),history(t.id).c_str())==0;
}
Cell empty(){
    Cell a{};for(int i=0;i<64;i+=8)a[i]=a[i+1]=255;
    a[67]=32;a[79]=a[82]=a[83]=255;return a;
}
Bytes compose(Ticket& t,const Bytes& old){
    if(!validate(t,old,false))return {};
    auto mod=SaveModel::FromBytes(old);
    auto r=t.sender?empty():t.item;
    auto expected=old;
    std::copy(r.begin(),r.end(),expected.begin()+at(t.pos));
    std::copy(expected.begin(),expected.end(),mod.bytes().begin());
    auto out=mod.Serialize();
    auto inv=DecodeSavedBags(out);
    auto* bag=lookup(inv,t.pos);
    if(!bag||out.size()!=expected.size()||!std::equal(expected.begin()+4,expected.end(),out.begin()+4))return {};
    if(t.sender){if(!free_for_review(*bag,t.pos.cell))return {};}
    else if(bag->rows[t.pos.cell].record!=r)return {};
    return out;
}
bool confirmed(Ticket& t,const Bytes& old,const Bytes& actual){
    if(actual.size()!=kSaveFileSize||old.size()!=actual.size()||actual[0x20eb14]!=old[0x20eb14]||
       !SaveModel::FromBytes(actual).valid())return false;
    auto expected=compose(t,old);
    if(expected.empty())return false;
    for(int i=0;i<3;i++)if(gift_inventory_hash(actual.data(),i)!=gift_inventory_hash(expected.data(),i))return false;
    return true;
}
// No deletion of the old file. In case of interruption restart only from an exact, verified state.
bool boot(){
    auto d=base(),f=file();Ticket t{};
    if(!exists(d+"ticket"))return true;
    if(!load(t))return !exists(d+"original.dat")||exists(f);
    if(marked(t,"applied")||(!t.sender&&!marked(t,"released")))return true;
    if(!exists(f) && !exists(d+"original.dat"))return false;
    // Keep previously completed tickets readable. Never start an old equipped debit.
    if(t.sender>1)return exists(f);
    auto old=readfile(d+"backup.dat");
    if(marked(t,"live10")){
        auto now=readfile(f);
        if(confirmed(t,old,now)){mark(t,"applied");return true;}
        return exists(f);
    }
    if(exists(d+"intent10_"+std::to_string(t.id)))return exists(f);
    if(old.empty())old=readfile(f);
    auto out=compose(t,old);
    if(out.empty()){std::puts("Party09: saved cell or identity changed, transaction held");return exists(f);}
    if(!publish(d+"backup.dat",old))return exists(f);
    if(exists(d+"original.dat")){
        if(readfile(d+"original.dat")!=old)return false;
        if(exists(f)){
            if(readfile(f)==out)mark(t,"applied");
            return true;
        }
    }else{
        if(readfile(f)!=old||!publish(d+"staged.dat",out))return true;
        if(rename(f.c_str(),(d+"original.dat").c_str()))return exists(f);
    }
    if(!exists(f)&&publish(d+"staged.dat",out)&&!rename((d+"staged.dat").c_str(),f.c_str())&&readfile(f)==out){
        mark(t,"applied");return true;
    }
    if(!exists(f))rename((d+"original.dat").c_str(),f.c_str());
    return readfile(f)==old;
}
}
}
namespace dcp::gift {
bool resuming(){
    using namespace dcp::online::pg;
    Ticket t{};
    return exists(base()+"ticket")&&(!load(t)||!marked(t,"applied")||!marked(t,t.sender?"ack":"released"));
}
Inventory VerifiedGift(int slot,uint64_t signature){
    using namespace dcp::online::pg;
    auto b=readfile(file());
    if(slot<0||slot>=3||b.size()!=kSaveFileSize||b[0x20eb14]!=slot||!signature||
       gift_inventory_hash(b.data(),slot)!=signature)
        return {false,"저장 결과 불일치 · 거래 중지",{}};
    auto inv=DecodeSavedBags(b);
    if(!inv.loaded||readfile(file())!=b)return {false,"저장 파일 확인 실패 · 거래 중지",{}};
    return inv;
}
Inventory BeginGift(){
    using namespace dcp::online::pg;
    auto inv=Load();if(!inv.loaded)return inv;
    auto bytes=readfile(file());
    auto dir=std::string(nx_platform_root())+"/party09_temp";
    mkdir(dir.c_str(),0700);
    auto snap=dir+"/last.dat",old=dir+"/previous.dat";
    if(bytes.size()!=kSaveFileSize||dcgift::load32(bytes.data())!=inv.revision||!SaveModel::FromBytes(bytes).valid())
        return {false,"저장 중 · 완료 후 다시 열어 주세요.",{}};
    if(readfile(snap)!=bytes){
        if(exists(snap)){
            if(exists(old)&&std::remove(old.c_str()))return {false,"임시 백업 폴더 확인 필요",{}};
            if(rename(snap.c_str(),old.c_str()))return {false,"이전 백업 보관 실패",{}};
        }
        if(!create(snap,bytes))return {false,"임시 백업 실패 · SD 여유 공간 확인",{}};
    }
    return inv;
}
}
extern "C" int party_gift_boot(void){return dcp::online::pg::boot()?1:0;}
