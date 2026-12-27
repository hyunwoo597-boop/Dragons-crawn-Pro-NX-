#include "texprep.h"
#include "cpkx.h"
#include "log.h"
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <errno.h>

extern int px_texprep_pack(const uint8_t *,size_t,const char *,volatile int *,int *);
static int suffix(const char *name,const char *s) { size_t n=strlen(name),m=strlen(s);return n>=m&&!strcasecmp(name+n-m,s); }
#ifndef _WIN32
static int folder_path(const char *title,char *out,size_t n) {
    if(!title[0] || strspn(title,"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=strlen(title))return -1;
    const char *base="sdmc:/switch/ps4nx";
    mkdir("sdmc:/switch",0777);mkdir(base,0777);
    snprintf(out,n,"%s/%s",base,title);mkdir(out,0777);
    snprintf(out,n,"%s/%s/cache",base,title);mkdir(out,0777);
    snprintf(out,n,"%s/%s/cache/texhalf",base,title);mkdir(out,0777);
    struct stat st;return stat(out,&st)||!S_ISDIR(st.st_mode)?-1:0;
}
int px_texprep_mark(const char *title,int count,char *err,size_t errsz) {
    char folder[256],path[300],tmp[320];
    if(folder_path(title,folder,sizeof folder))goto fail;
    snprintf(path,sizeof path,"%s/prepared.txt",folder);
    snprintf(tmp,sizeof tmp,"%s.install.part",path);
    FILE *f=fopen(tmp,"wb");if(!f)goto fail;
    int ok=fprintf(f,"%d\n",count)>0;if(fclose(f))ok=0;
    if(!ok||rename(tmp,path)){remove(tmp);goto fail;}
    return 0;
fail:
    px_errf(err,errsz,"텍스처 준비 완료 정보를 저장하지 못했어요.");return -1;
}
#endif
/* Dragon's Crown Pro: every pack must be read. Another title (Odin Sphere ...) has packs the BC7 reader does not
 * know: those are skipped, and the game is installed with the textures that could be prepared (the runtime halves the
 * rest while playing). */
static int is_dcp_title(const char *id) {
    static const char *const dcp[] = {"CUSA10209", "CUSA07001", "CUSA10454", "CUSA10487"};
    for (size_t i = 0; i < sizeof dcp / sizeof dcp[0]; ++i) if (!strcmp(id, dcp[i])) return 1;
    return 0;
}
static int open_archive(px_cpk *c,px_game *g,const px_gfile *f,px_prompt_patch *p,px_prompt_patch *m,char *err,size_t errsz) {
    // Same last-patch-wins order as px_convert.
    px_prompt_patch *patch=m&&!strcasecmp(f->rel,m->archive)?m:p&&!strcasecmp(f->rel,p->archive)?p:NULL;
    return px_cpk_open_reader(c,g,f,patch?px_prompts_read:NULL,patch,err,errsz);
}
int px_texprep_game_at(px_game *g,px_prompt_patch *p,px_prompt_patch *m,const char *folder,
                    void (*progress)(void *,int,uint64_t,uint64_t),void *user,
                    volatile int *cancel,int *count,char *err,size_t errsz) {
    *count=0;
    uint64_t total=0,done=0,skipped=0;
    const int strict=is_dcp_title(g->title_id);
    for(int pass=0;pass<2;++pass){
        for(int i=0;i<g->file_count;++i){
            if(cancel&&*cancel)goto cancelled;
            const px_gfile *f=&g->files[i];
            if(!suffix(f->rel,".cpk")&&!suffix(f->rel,".ftx"))continue;
            if(suffix(f->rel,".ftx")){
                if(!pass){++total;continue;}
                size_t size=0;uint8_t *data=px_game_read_all(g,f,&size);
                int rc=data?px_texprep_pack(data,size,folder,cancel,count):-1;free(data);
                if(rc && strict){px_errf(err,errsz,"텍스처 최적화 실패: %.180s",f->rel);return -1;}
                if(rc){if(cancel&&*cancel)goto cancelled;++skipped;px_log("texprep: skipped %s",f->rel);}
                if(progress)progress(user,2,++done,total);
                continue;
            }
            px_cpk c;
            if(open_archive(&c,g,f,p,m,err,errsz)){
                if(strict)return -1;
                if(pass)px_log("texprep: skipped archive %s",f->rel);
                continue;
            }
            for(int k=0;k<c.count;++k){
                if(cancel&&*cancel){px_cpk_close(&c);goto cancelled;}
                const px_cpk_entry *e=&c.entries[k];
                if(!suffix(e->path,".ftx"))continue;
                if(!pass){++total;continue;}
                size_t size=0;uint8_t *data=px_cpk_read(&c,e,&size);
                int rc=data?px_texprep_pack(data,size,folder,cancel,count):-1;free(data);
                if(rc && strict){px_errf(err,errsz,"텍스처 최적화 실패: %.180s",e->path);px_cpk_close(&c);return -1;}
                if(rc){if(cancel&&*cancel){px_cpk_close(&c);goto cancelled;}++skipped;px_log("texprep: skipped %s/%s",f->rel,e->path);}
                if(progress)progress(user,2,++done,total);
            }
            px_cpk_close(&c);
        }
        if(!pass){
            if(!total){
                if(!strict){px_log("texprep: no texture packs in %s, skipped",g->title_id);return 0;}
                px_errf(err,errsz,"게임 텍스처 파일을 찾지 못했어요.");return -1;
            }
            if(progress)progress(user,2,0,total);
        }
    }
    px_log("texprep: %d optimized textures from %llu packs, %llu skipped",*count,(unsigned long long)total,(unsigned long long)skipped);
    return 0;
cancelled:
    px_errf(err,errsz,"텍스처 최적화를 취소했어요.");return -1;
}

#ifndef _WIN32
int px_texprep_game(px_game *g,px_prompt_patch *p,px_prompt_patch *m,
                    void (*progress)(void *,int,uint64_t,uint64_t),void *user,
                    volatile int *cancel,int *count,char *err,size_t errsz) {
    char folder[256];
    if(folder_path(g->title_id,folder,sizeof folder)){px_errf(err,errsz,"텍스처 캐시 폴더를 만들지 못했어요.");return -1;}
    return px_texprep_game_at(g,p,m,folder,progress,user,cancel,count,err,errsz);
}
#endif
