// SPDX-License-Identifier: GPL-2.0-or-later
#include <atomic>
#include <chrono>
#include <cstdio>
#include <random>
#include "video_core/renderer_opengl/gl_half_loader.h"
using namespace OpenGL;
#define CHECK(x) do{ if(!(x)){std::printf("FAIL %d %s\n",__LINE__,#x);return 1;} }while(0)
int main(){
 std::mt19937 rng(1);
 {HalfMemory m; const size_t n=4u<<20; auto make=[&](u8 v){std::vector<u8> d(n);for(size_t i=0;i<n;++i)d[i]=u8(i*7+v);return d;};
  for(u8 k=1;k<=5;++k){auto d=make(k);m.Put(k,d.data(),n,16u<<20);CHECK(m.Bytes()<=(16u<<20));}
  CHECK(!m.Find(1)); for(u8 k=2;k<=5;++k){auto d=make(k);const auto*p=m.Find(k);CHECK(p&&p->Size()==n);size_t at=0;for(size_t i=0;i<p->Count();++i){CHECK(!std::memcmp(p->Data(i),d.data()+at,p->Length(i)));at+=p->Length(i);}CHECK(at==n);}
  m.Find(2); auto d=make(6);m.Put(6,d.data(),n,16u<<20);CHECK(m.Find(2)&&!m.Find(3)); m.Put(7,d.data(),n,1u<<20);CHECK(!m.Find(7)); m.Trim(0);CHECK(m.Bytes()==0&&!m.Find(2)); m.Trim(0);
  std::vector<u8> odd(300001,9);m.Put(8,odd.data(),odd.size(),1u<<20);CHECK(m.Find(8)->Count()==3&&m.Find(8)->Length(2)==300001-262144);}
 {std::atomic<int> started{0}; HalfLoader l([](HalfJob&j){std::this_thread::sleep_for(std::chrono::milliseconds(2));j.out.assign(j.out_rows,u8(j.key));j.ok=j.key%5!=0;},[&]{++started;});
  std::vector<u64> ids; for(u64 k=1;k<=20;++k){HalfJob j;j.key=k;j.out_rows=100;ids.push_back(l.Submit(std::move(j)));} CHECK(l.Unfinished()>0);
  size_t got=0;while(got<20){HalfJob j;if(!l.Take(j)){std::this_thread::sleep_for(std::chrono::milliseconds(1));continue;}CHECK(j.id==ids[got]&&j.key==got+1&&j.ok==(j.key%5!=0)&&j.out.size()==100&&j.out[7]==u8(j.key));++got;}
  CHECK(l.Unfinished()==0&&started==1); for(int k=0;k<5;++k)l.Submit(HalfJob{});}
 {HalfLoader never([](HalfJob&){},{});}
 {std::atomic<int> started{0}; BandPool p([&](int){++started;}); for(int r=0;r<3000;++r){const u32 n=rng()%40;std::vector<std::atomic<int>> hit(n);p.Run(n,[&](u32 b){++hit[b];});for(auto&h:hit)CHECK(h==1);} CHECK(started==2);}
 std::puts("half loader ok");}
