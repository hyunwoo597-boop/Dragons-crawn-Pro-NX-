// SPDX-License-Identifier: GPL-2.0-or-later
// A big texture untiled in bands by several threads against the whole at once.
#include <cstdio>
#include <random>
#include <vector>
#include "video_core/renderer_opengl/gl_detile.h"
#include "video_core/renderer_opengl/gl_half_loader.h"
using namespace OpenGL;
int main(){
 std::mt19937_64 rng(2); BandPool pool([](int){}); int tried=0;
 for(auto [mode,arr]:{std::pair{13,AmdGpu::ArrayMode::Array1DTiledThin1},std::pair{14,AmdGpu::ArrayMode::Array2DTiledThin1},std::pair{10,AmdGpu::ArrayMode::Array2DTiledThin1}}) for(u32 bits:{32u,64u,128u}){
  const TilingParams t{AmdGpu::TileMode(mode),arr,bits,1,false,0}; const u32 pitch=512,rows=520; const size_t n=size_t(pitch)*rows*bits/8;
  std::vector<u8> in(n+(1u<<20)),a(n,1),b(n,1); for(size_t i=0;i+8<=in.size();i+=8){u64 v=rng();std::memcpy(&in[i],&v,8);}
  const SurfaceTiler s{t,pitch,rows}; s.Detile(in.data(),in.size(),a.data(),1);
  pool.Run((rows+63)/64,[&](u32 k){s.Detile(in.data(),in.size(),b.data(),1,k*64,std::min((k+1)*64,rows));});
  if(a!=b){std::printf("FAIL mode %d bits %u\n",mode,bits);return 1;} ++tried; }
 std::printf("bands ok (%d layouts)\n",tried);}
