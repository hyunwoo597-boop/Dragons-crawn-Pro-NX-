// SPDX-License-Identifier: GPL-2.0-or-later
// Merged draws against a plain expansion of every primitive (random draws, strides and layouts).
#include "video_core/renderer_opengl/gl_draw_batch.h"
#include <cstdio>
#include <random>
using namespace OpenGL; using T=DrawBatch::Topology; using R=DrawBatch::Result;
#define CHECK(x) do{ if(!(x)){std::printf("FAIL %d %s\n",__LINE__,#x);return 1;} }while(0)
struct Tri{std::vector<u8> v[3];bool operator==(const Tri&)const=default;};
int main(){
 std::mt19937 rng(7); int f1,f2,f3; const void*fm[3]={&f1,&f2,&f3}; u64 added=0,unfit=0;
 for(int round=0;round<3000;++round){
  DrawBatch b; std::vector<Tri> want; std::vector<std::vector<u8>> mem; 
  const bool pf=rng()%2; const int na=1+rng()%5; std::array<u32,5> by; for(int a=0;a<5;a++){const u32 o[]={4,8,12,16,2,6};by[a]=o[rng()%6];}
  const int nd=1+rng()%60;
  for(int d=0;d<nd;++d){
   T t=T(rng()%3); u32 cnt=rng()%14; const bool idx=rng()%4; const bool rst=rng()%2; const u32 first=rng()%5;
   std::vector<u16> ix(cnt); const u32 lowb=rng()%50; for(auto&i:ix) i=lowb+rng()%std::max(cnt,1u); if(rst&&cnt&&rng()%9==0) ix[rng()%cnt]=0xffff;
   std::vector<DrawBatch::Source> s; std::vector<std::vector<u8>> m;
   for(int a=0;a<na;a++){u32 st=rng()%6==0?0:by[a]+(rng()%3)*4; u64 sz=u64(st)*(rng()%8?80:20)+by[a]; m.emplace_back(sz); for(auto&x:m.back())x=rng(); }
   for(int a=0;a<na;a++){u32 st=0; /*recover*/ st=(m[a].size()-by[a]); u32 n=0; for(u32 q:{80u,20u}) if(st%q==0&&st/q>=by[a]&&st/q<=by[a]+8){n=st/q;break;} if(st==0)n=0; s.push_back({m[a].data(),m[a].size(),fm[a%3],n,by[a],u32(a*2)});}
   R r=b.Add(t,idx?ix.data():(const u16*)nullptr,cnt,rst,pf,first,s);
   bool bad=cnt<3; u32 hi=0,lo=~0u; for(u32 i=0;i<cnt;i++){u32 v=idx?ix[i]:i; if(idx&&rst&&v==0xffff)bad=true; hi=std::max(hi,v);lo=std::min(lo,v);} 
   if(!bad&&hi-lo>=2*cnt)bad=true;
   if(!bad)for(auto&x:s) if((u64(hi)+first)*x.stride+x.bytes>x.size)bad=true;
   CHECK(bad==(r==R::Unfit)); if(r==R::Unfit){unfit++;continue;} CHECK(r==R::Added); added++;
   auto vert=[&](u32 i){std::vector<u8> o; u32 v=(idx?ix[i]:i)+first; for(auto&x:s)o.insert(o.end(),x.data+u64(v)*x.stride,x.data+u64(v)*x.stride+x.bytes); return o;};
   auto add=[&](u32 a,u32 bb,u32 c){want.push_back({vert(a),vert(bb),vert(c)});};
   if(t==T::TriangleList) for(u32 i=0;i+2<cnt;i+=3) add(i,i+1,i+2);
   else if(t==T::TriangleStrip) for(u32 i=0;i+2<cnt;i++){ if(i%2==0)add(i,i+1,i+2); else if(pf)add(i,i+2,i+1); else add(i+1,i,i+2);} 
   else for(u32 i=0;i+2<cnt;i++){ if(pf)add(i+1,i+2,0); else add(0,i+1,i+2);} 
  }
  // decode
  const u32 first=rng()%100000; auto v=b.Vertices(); auto ind=b.IndicesFrom(first); CHECK(std::has_single_bit(std::max(b.Stride(),1u))); CHECK(ind.size()==want.size()*3);
  for(size_t t=0;t<want.size();t++) for(int c=0;c<3;c++){u32 i=ind[t*3+c]-first; std::vector<u8> o; CHECK(size_t(i+1)*b.Stride()<=v.size()); for(auto&a:b.Layout())o.insert(o.end(),v.data()+i*b.Stride()+a.offset,v.data()+i*b.Stride()+a.offset+a.bytes); CHECK(o==want[t].v[c]);}
 }
 // full by size and by layout
 DrawBatch b; std::vector<u8> m(64*16,1); std::array<DrawBatch::Source,1> s{{{m.data(),m.size(),&f1,16,16,0}}}; int n=0; R r; while((r=b.Add<u16>(T::TriangleFan,nullptr,4,false,false,0,s))==R::Added)n++; CHECK(r==R::Full&&n>1000); CHECK(b.IndicesFrom(0).size()<=DrawBatch::MaxIndices); b.Clear(); CHECK(b.Empty());
 CHECK(b.Add<u16>(T::TriangleFan,nullptr,4,false,false,0,s)==R::Added); auto s2=s; s2[0].format=&f2; CHECK(b.Add<u16>(T::TriangleFan,nullptr,4,false,false,0,s2)==R::Full); b.Clear(); CHECK(b.Add<u16>(T::TriangleFan,nullptr,4,false,false,0,s2)==R::Added);
 std::printf("ok added=%llu unfit=%llu merged-until-full=%d\n",(unsigned long long)added,(unsigned long long)unfit,n);
}
