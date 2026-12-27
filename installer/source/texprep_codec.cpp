// Use the runtime's exact FTX parser, BC7 codec, and cache key.
#define XXH_INLINE_ALL
#include "../../launcher/game_texture.cpp"
#include "../../src/texhalf_codec.h"
#include <cstdio>
#include <sys/stat.h>
#include <string>
#include <vector>
#ifdef _WIN32
#include <filesystem>
#include "../../windows/win_compat.h"
#endif
extern "C" int px_texprep_pack(const uint8_t *pack, size_t size, const char *folder,
                              volatile int *cancel, int *found) {
    try {
        const std::span<const uint8_t> bytes(pack,size);
        const size_t n=dcp::FtxSurfaceCount(bytes);
        if (!n || n>size/0x100) return -1;
        for(size_t i=0;i<n;++i) {
            if(cancel && *cancel) return -1;
            std::string why;
            const auto l=dcp::FtxLayoutOfAny(bytes,i,&why); // BC7, or BC3 (Odin Sphere)
            if(!l) {
                // Other formats are not candidates for the BC7 half-resolution cache.
                if(why=="not a BC7 surface" || why=="odd surface size" || why=="unsupported tiling") continue;
                return -1;
            }
            if((l->width<4096 && l->height<4096) || l->width%8 || l->height%8) continue;
            const uint32_t w=l->width,h=l->height,cols=w/4,rows=h/4;
            if(l->tiling==13 && (cols%8 || rows%8)) return -1;
            const size_t stride=size_t(cols)*16, expected=stride*rows/4;
            std::vector<uint8_t> linear(stride*rows);
            for(uint32_t y=0;y<rows;++y){
                if(cancel && *cancel) return -1;
                for(uint32_t x=0;x<cols;++x){
                    const auto off=dcp::FtxBlockOffset(*l,x,y);
                    if(off>size || size-off<16) return -1;
                    std::memcpy(linear.data()+size_t(y)*stride+size_t(x)*16,pack+off,16);
                }
            }
            const auto key=dcp::texhalf::HalfCacheKey(linear.data(),stride,stride,rows,w,h,l->bc3);
            char name[32]; std::snprintf(name,sizeof name,"/%016llx.bc7",(unsigned long long)key);
            const std::string path=std::string(folder)+name;
#ifdef _WIN32
            const auto dest=std::filesystem::u8path(path);
            if(std::filesystem::is_regular_file(dest) && std::filesystem::file_size(dest)==expected){++*found;continue;}
#else
            struct stat st{};
            if(!stat(path.c_str(),&st) && S_ISREG(st.st_mode) && size_t(st.st_size)==expected){++*found;continue;}
#endif
            const std::string tmp=path+".install.part";
            // Banded output avoids allocating a second large image.
            std::vector<uint8_t> band(stride/2*8);
#ifdef _WIN32
            FILE *f=px_win_fopen(tmp.c_str(),"wb");
#else
            FILE *f=std::fopen(tmp.c_str(),"wb");
#endif
            if(!f) return -1;
            bool ok=true;
            for(uint32_t y=0;y<rows/2 && ok;y+=8){
                if(cancel && *cancel){ok=false;break;}
                const uint32_t r=std::min(8u,rows/2-y);
                dcp::texhalf::HalveBc7Rows(linear.data(),stride,band.data(),cols/2,y,r,l->bc3);
                const size_t len=stride/2*r;
                ok=std::fwrite(band.data(),1,len,f)==len;
            }
            if(std::fclose(f)) ok=false;
#ifdef _WIN32
            if(!ok || px_win_rename(tmp.c_str(),path.c_str())) {px_win_remove(tmp.c_str());return -1;}
            if(std::filesystem::file_size(dest)!=expected) return -1;
#else
            if(!ok || std::rename(tmp.c_str(),path.c_str())) {std::remove(tmp.c_str());return -1;}
            if(stat(path.c_str(),&st) || size_t(st.st_size)!=expected) return -1;
#endif
            ++*found;
        }
        return 0;
    } catch (...) { return -1; }
}
