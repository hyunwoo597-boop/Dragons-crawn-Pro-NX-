// SPDX-License-Identifier: GPL-2.0-or-later
// The quarter looks against the full look, and the pieces against the whole.
#include <chrono>
#include <cstdio>
#include <random>
#include "video_core/renderer_opengl/gl_content_check.h"
using namespace OpenGL;
#define CHECK(x) do{ if(!(x)){std::printf("FAIL %d %s\n",__LINE__,#x);return 1;} }while(0)
// SampledHash of gl_texture_cache.cpp, plain loop
static u64 Full(const u8* data,u64 size,ContentCheck* c){
 constexpr u64 Windows=1024,Window=32; static u8 g[(Windows+1)*Window]; const u64 span=size-Window;
 std::memcpy(g,data,Window); std::memcpy(g+Window,data+span,Window);
 for(u64 i=1;i<Windows;++i){const u64 j=((i*0x9E3779B97F4A7C15ull)>>40)%(span/Windows+1); const u64 o=(span*i/Windows+j)&~u64(15); std::memcpy(g+(i+1)*Window,data+std::min(o,span),Window);}
 const u64 h=XXH3_64bits_withSeed(g,sizeof g,size); if(c)c->TakeParts(g,size,h); return h;}
int main(){
 std::mt19937_64 rng(3); unsigned seen=0,missed=0;
 for(u64 size:{32784ull,40000ull,65536ull,131072ull,1398128ull,4194304ull,5592448ull,16777216ull,22369664ull}){
  std::vector<u8> m(size); for(u64 i=0;i+8<=size;i+=8){const u64 v=rng();std::memcpy(&m[i],&v,8);}
  ContentCheck c; const u64 h=Full(m.data(),size,&c); CHECK(c.sampled==h&&c.has_parts);
  for(u64 f=0;f<8;++f) CHECK(c.PartUnchanged(m.data(),size,f));
  c.TakePieces(m.data(),size,0);
  for(u32 i=0;i<2*c.pieces.size();++i) CHECK(c.NextPieceUnchanged(m.data(),size,i));
  for(int r=0;r<60;++r){ // a change the full look sees is seen within four frames, and only then
   auto k=m; const u64 n=std::min<u64>(size/4,1+rng()%(size/50)), at=rng()%(size-n); for(u64 i=at;i<at+n;++i)k[i]^=0x5a;
   const bool full=Full(k.data(),size,nullptr)!=h; bool part=false; const u64 f0=rng()%100; for(u64 f=f0;f<f0+4;++f) part|=!c.PartUnchanged(k.data(),size,f);
   CHECK(full==part); ++(full?seen:missed);
   bool piece=false; for(u32 i=0;i<c.pieces.size();++i) piece|=!c.NextPieceUnchanged(k.data(),size,i); CHECK(piece);
  }
  // another picture altogether: seen in the very first frame, whichever quarter it is
  auto k=m; for(auto&x:k)x=~x; for(u64 f=0;f<4;++f) CHECK(!c.PartUnchanged(k.data(),size,f));
 }
 // cost of a fight's frame: 50 atlases, 4.6 MiB each
 {const u64 size=4u<<20; std::vector<std::vector<u8>> t(50,std::vector<u8>(size)); std::vector<ContentCheck> c(50); u64 x=0;
  for(auto&v:t)for(u64 i=0;i<size;i+=64)v[i]=rng(); for(int i=0;i<50;++i){Full(t[i].data(),size,&c[i]);c[i].TakePieces(t[i].data(),size,0);}
  auto now=[]{return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();};
  double a=now(); for(int f=0;f<256;++f){for(int i=0;i<50;++i)x+=Full(t[i].data(),size,nullptr); if(f%64<50)x+=XXH3_64bits(t[f%64].data(),size);} double b=now();
  for(int f=1;f<=256;++f)for(int i=0;i<50;++i){x+=c[i].PartUnchanged(t[i].data(),size,f); if(c[i].PieceDue(f))x+=c[i].NextPieceUnchanged(t[i].data(),size,f);} double e=now();
  std::printf("before %.3f ms, now %.3f ms a frame (%llu)\n",(b-a)/256,(e-b)/256,(unsigned long long)x&1);}
 std::printf("ok: %u changes seen, %u outside the windows found in the pieces\n",seen,missed);
}
