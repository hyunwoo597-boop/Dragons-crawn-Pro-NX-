#define XXH_INLINE_ALL
#include "../../src/texhalf_codec.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>
extern "C" int px_texprep_pack(const uint8_t*,size_t,const char*,volatile int*,int*);
static void put(std::vector<uint8_t>& p,size_t off,uint32_t v) {
    for(int i=0;i<4;++i)p[off+i]=uint8_t(v>>(8*i));
}
int main(){
    constexpr unsigned w=4096,h=64,cols=w/4,rows=h/4;
    const size_t stride=cols*16, off=0x140;
    std::vector<uint8_t> ftx(off+stride*rows);
    memcpy(ftx.data(),"FTEX",4);put(ftx,8,0x20);put(ftx,12,1);
    memcpy(ftx.data()+0x20,"FTX0",4);put(ftx,0x28,0x20);
    memcpy(ftx.data()+0x40,"GNF ",4);
    put(ftx,0x54,41u<<20);put(ftx,0x58,(w-1)|((h-1)<<14));put(ftx,0x5c,13u<<20);
    std::vector<uint8_t> linear(stride*rows);
    uint8_t rgba[64], block[16];
    const auto layout=dcp::FtxLayoutOf(ftx,0);assert(layout);
    for(unsigned y=0;y<rows;++y)for(unsigned x=0;x<cols;++x){
        for(unsigned t=0;t<16;++t){
            rgba[t*4]=uint8_t(x);rgba[t*4+1]=uint8_t(y*12);
            rgba[t*4+2]=uint8_t(t*8);rgba[t*4+3]=255;
        }
        dcp::EncodeBc7Block(rgba,block);
        memcpy(linear.data()+y*stride+x*16,block,16);
        memcpy(ftx.data()+dcp::FtxBlockOffset(*layout,x,y),block,16);
    }
    // Check the exact same dimensions, key and byte stream as the runtime.
    auto folder=std::filesystem::temp_directory_path()/"dcp-texprep-test";
    std::filesystem::remove_all(folder);std::filesystem::create_directory(folder);
    volatile int cancel=0;int found=0;
    assert(px_texprep_pack(ftx.data(),ftx.size(),folder.c_str(),&cancel,&found)==0 && found==1);
    const auto hash=dcp::texhalf::HalfCacheKey(linear.data(),stride,stride,rows,w,h);
    char file[32];snprintf(file,sizeof file,"%016llx.bc7",(unsigned long long)hash);
    auto path=folder/file;assert(std::filesystem::file_size(path)==stride*rows/4);
    std::ifstream in(path,std::ios::binary);
    std::vector<uint8_t> actual((std::istreambuf_iterator<char>(in)),{});
    std::vector<uint8_t> expected(stride*rows/4);
    dcp::texhalf::HalveBc7Rows(linear.data(),stride,expected.data(),cols/2,0,rows/2);
    assert(actual==expected);
    assert(px_texprep_pack(ftx.data(),ftx.size(),folder.c_str(),&cancel,&found)==0 && found==2);
    cancel=1;assert(px_texprep_pack(ftx.data(),ftx.size(),folder.c_str(),&cancel,&found)!=0 && found==2);
    cancel=0;assert(px_texprep_pack(ftx.data(),0x100,folder.c_str(),&cancel,&found)!=0);
    std::filesystem::remove_all(folder);
    puts("Installer/runtime BC7 cache equivalence, reuse, cancellation and truncated-input checks passed");
}
