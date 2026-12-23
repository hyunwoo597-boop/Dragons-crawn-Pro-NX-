#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "switch.h"
#include "private.h"
static u32 done, sub, hnd, maps, vas, waits, polls; static int oom;
Result nvMapCreate(NvMap*m,void*p,u32 s,u32 a,NvKind k,bool c){ if(oom&&maps>200)return 5; m->handle=++hnd;m->p=p;m->size=s;maps++;return 0;} void nvMapClose(NvMap*m){maps--;}
Result nvMapLoadRemote(NvMap*m,u32 n){return 1;} u32 nvMapGetHandle(NvMap*m){return m->handle;} u32 nvMapGetId(NvMap*m){return m->handle;} u32 nvMapGetSize(NvMap*m){return m->size;}
Result nvAddressSpaceMap(NvAddressSpace*a,u32 h,bool c,NvKind k,u64*o){*o=(u64)h<<32;vas++;return 0;} Result nvAddressSpaceUnmap(NvAddressSpace*a,u64 o){vas--;return 0;} Result nvAddressSpaceCreate(NvAddressSpace*a,u32 b){return 0;} void nvAddressSpaceClose(NvAddressSpace*a){}
Result nvFenceWait(NvFence*f,s32 t){ if((s32)(done-f->value)>=0)return 0; if(t==0){polls++;return 1;} waits++; done=f->value; return 0; }
const nvioctl_gpu_characteristics* nvGpuGetCharacteristics(void){static nvioctl_gpu_characteristics c={0x120,0x20000};return &c;}
void cli_map_free(struct nouveau_client*c){} struct nouveau_pushbuf* cli_push_get(struct nouveau_client*c,struct nouveau_bo*b){return 0;} int nouveau_pushbuf_kick(struct nouveau_pushbuf*p,struct nouveau_object*o){return 0;}
extern unsigned ob_bo_created,ob_bo_reused,ob_bo_live,ob_bo_failed;
#define N 4000
static struct nouveau_bo* L[N]; static u32 stamp[N], lastfence[1<<24>>4];
#define CHECK(c) do{ if(!(c)){ printf("실패 %s:%d\n",#c,__LINE__); exit(1);} }while(0)
int main(){ struct nouveau_drm*d; nouveau_drm_new(0,&d); struct nouveau_device*dev; CHECK(!nouveau_device_new(&d->client,0,0,0,&dev)); srand(1); sub=0xFFFFF000u; done=sub;  /* 펜스 값이 넘어가는 경우 포함 */
 for(long it=0;it<6000000;it++){ int i=rand()%N; if(it==3000000)oom=1; if(it==3200000)oom=0;
  if(!L[i]){ union nouveau_bo_config c; memset(&c,0,sizeof c); c.nvc0.memtype=rand()%2?0xfe:0; c.nvc0.tile_mode=rand()%5; u64 sz=(rand()%10?rand()%16+1:rand()%300+1)*3000; u32 fl=rand()%2?NOUVEAU_BO_GART:NOUVEAU_BO_GART|NOUVEAU_BO_MAP; u32 al=rand()%8?0:0x20000;
    int r=nouveau_bo_new(dev,fl,al,sz,&c,&L[i]); if(r){CHECK(oom);L[i]=0;continue;}
    struct nouveau_bo_priv*p=nouveau_bo(L[i]); CHECK(L[i]->size>=sz&&L[i]->size<sz+4096); CHECK(p->cache_kind==c.nvc0.memtype&&p->cache_flags==fl&&p->cache_align>=al); CHECK(!L[i]->map&&L[i]->config.nvc0.tile_mode==c.nvc0.tile_mode); CHECK((s32)p->fence.id<0);
    u32 h=L[i]->handle; CHECK(!lastfence[h%(1<<20)]||(s32)(done-lastfence[h%(1<<20)])>=0); /* GPU가 쓰는 중이면 안 됨 */
    nouveau_bo_map(L[i],NOUVEAU_BO_WR,0); stamp[i]=rand(); *(u32*)L[i]->map=stamp[i]; ((char*)L[i]->map)[L[i]->size-1]=1;
  } else { CHECK(*(u32*)nouveau_bo(L[i])->map_addr==stamp[i]);
    if(rand()%3){ struct nouveau_bo_priv*p=nouveau_bo(L[i]); p->fence.id=7; p->fence.value=++sub; if(!sub)p->fence.value=++sub; p->access|=NOUVEAU_BO_WR; lastfence[L[i]->handle%(1<<20)]=sub; }
    if(rand()%2) nouveau_bo_ref(NULL,&L[i]); }
  if(rand()%4==0 && (s32)(sub-done)>300) done+=rand()%400>(int)(sub-done)?sub-done:rand()%200; }
 int live=0; for(int i=0;i<N;i++) if(L[i]) live++; CHECK((unsigned)live==ob_bo_live); printf("통과: 새로 %u 재활용 %u 살아있음 %u 보관 포함 %u(=%u) 실패후 재시도 %u, 기다림 %u\n",ob_bo_created,ob_bo_reused,ob_bo_live,maps,vas,ob_bo_failed,waits); }
