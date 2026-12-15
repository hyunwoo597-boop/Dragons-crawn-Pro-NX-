// Shared file/save helpers for party trade (format 11). The legacy
// format-10 single-gift path (party09 tickets) was removed in trade5;
// leftover party09*/party09_temp folders on SD are deletable.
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
bool same(Cell a,Cell b){
    for(int i=0;i<64;i+=8){a[i+2]=b[i+2];a[i+3]=b[i+3];}
    return a==b;
}
Cell empty(){
    Cell a{};for(int i=0;i<64;i+=8)a[i]=a[i+1]=255;
    a[67]=32;a[79]=a[82]=a[83]=255;return a;
}
} // namespace pg
} // namespace dcp::online
namespace dcp::online { namespace pg { bool trade_resuming(); bool boot11(); } }
namespace dcp::gift {
bool resuming(){return dcp::online::pg::trade_resuming();}
Inventory VerifiedGift(int slot,uint64_t signature){
    using namespace dcp::online::pg;
    auto b=readfile(file());
    if(slot<0||slot>=3||b.size()!=kSaveFileSize)
        return {false,"저장 결과 불일치(크기) · 거래 중지",{}};
    if(b[0x20eb14]!=slot)
        return {false,"저장 결과 불일치(DATA) · 거래 중지",{}};
    if(!signature||gift_inventory_hash(b.data(),slot)!=signature)
        return {false,"저장 결과 불일치(해시) · 거래 중지",{}};
    auto inv=DecodeSavedBags(b);
    if(!inv.loaded||readfile(file())!=b)return {false,"저장 파일 확인 실패 · 거래 중지",{}};
    return inv;
}
Inventory BeginGift(){
    using namespace dcp::online::pg;
    auto inv=Load();if(!inv.loaded)return inv;
    auto bytes=readfile(file());
    auto dir=std::string(nx_platform_root())+"/party_trade_temp";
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
extern "C" int party_gift_boot(void){return dcp::online::pg::boot11()?1:0;}
