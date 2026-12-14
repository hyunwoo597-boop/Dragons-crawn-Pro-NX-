// Windows x64 CLI backing the Korean GUI. All game inputs stay on the local computer.
#include "win_compat.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <array>
#include <stdexcept>
#include <algorithm>
#include <memory>
#include <chrono>
extern "C" {
#include "../installer/source/convert.h"
#include "../installer/source/texprep.h"
#include "../installer/source/log.h"
}
namespace fs=std::filesystem;
static std::string utf8(const fs::path &p) {
    const auto s=p.u8string();return std::string(s.begin(),s.end());
}
static std::vector<uint8_t> read(const fs::path& p,bool required=true) {
    std::ifstream f(p,std::ios::binary);
    if(!f){if(required)throw std::runtime_error("Cannot open: "+utf8(p));return {};}
    return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}
static void progress(void*,int phase,uint64_t done,uint64_t total){
    static int last=-1,last_phase=-1;
    const int pct=total?int(100.0*done/total):0;
    if(pct==last&&last_phase==phase&&done!=total)return;
    last=pct;last_phase=phase;
    std::cout<<"PROGRESS "<<phase<<" "<<done<<" "<<total<<std::endl;
}
struct Input {
    px_game g{};px_analysis a{};px_prompt_patch prompts{},manual{};
    ~Input(){px_prompts_free(&prompts);px_prompts_free(&manual);px_analysis_free(&a);px_game_close(&g);}
};
struct Cleanup {
    fs::path cache,partial;
    ~Cleanup(){std::error_code ec;if(!partial.empty())fs::remove(partial,ec);if(!cache.empty())fs::remove_all(cache,ec);}
};
struct CacheFile {fs::path path;};
static int cache_read(void *ctx,uint64_t off,void *buf,size_t n){
    const auto& p=static_cast<CacheFile*>(ctx)->path;
    FILE *f=_wfopen(p.c_str(),L"rb");if(!f)return -1;
    const int rc=_fseeki64(f,(int64_t)off,SEEK_SET)||fread(buf,1,n,f)!=n?-1:0;
    fclose(f);return rc;
}
static void require(bool ok,const char *msg){if(!ok)throw std::runtime_error(msg);}
int wmain(int argc,wchar_t**argv){
    SetConsoleOutputCP(CP_UTF8);
    if(argc==2 && std::wstring(argv[1])==L"--version"){std::cout<<"Dragons Crown Nx Windows 1.0"<<std::endl;return 0;}
    if(argc!=6){std::cerr<<"Usage: dcp_convert.exe base.pkg update.pkg-or-- prod.keys output.nsp assets-folder"<<std::endl;return 2;}
    try{
        const fs::path base=fs::absolute(argv[1]),update=std::wstring(argv[2])==L"-"?fs::path():fs::absolute(argv[2]);
        const fs::path keys=fs::absolute(argv[3]),out=fs::absolute(argv[4]),assets=fs::absolute(argv[5]);
        require(fs::is_regular_file(base),"Base PKG missing");
        require(update.empty()||fs::is_regular_file(update),"Update PKG missing");
        require(out.extension()==L".nsp" || out.extension()==L".NSP","Output must end in .nsp");
        require(!fs::exists(out),"Output already exists. Choose a new name.");
        require(fs::is_directory(out.parent_path()),"Output folder missing");
        Cleanup cleanup;
        const auto suffix=L".dcp-"+std::to_wstring(GetCurrentProcessId());
        const auto cache=out.parent_path()/(L"texcache"+suffix);
        const auto partial_path=out.parent_path()/(out.filename().wstring()+suffix+L".part");
        require(!fs::exists(cache)&&!fs::exists(partial_path),"Temporary path already exists");
        require(fs::create_directory(cache),"Cannot create cache folder");
        cleanup.cache=cache;cleanup.partial=partial_path;
        char err[512]{};
        Input in;
        std::cout<<"원본 게임 분석 중..."<<std::endl;
        const auto b=utf8(base),u=utf8(update);
        if(px_game_open_pkg(&in.g,b.c_str(),update.empty()?nullptr:u.c_str(),err,sizeof err))throw std::runtime_error(err);
        const std::string tid=in.g.title_id;
        require(tid=="CUSA10209"||tid=="CUSA07001"||tid=="CUSA10454"||tid=="CUSA10487","Unsupported Dragon's Crown Pro title ID");
        if(px_analyze(&in.g,&in.a,err,sizeof err))throw std::runtime_error(err);
        std::cout<<in.g.title<<" | "<<tid<<" | "<<in.g.app_ver<<" | missing imports: "<<in.a.runtime_missing<<std::endl;
        px_convert_opts o{};
        auto k=read(keys);k.push_back(0);
        int key_rc=px_keys_parse(reinterpret_cast<const char*>(k.data()),&o.keys);
        SecureZeroMemory(k.data(),k.size());require(!key_rc,"Invalid prod.keys");
        auto nso=read(assets/"runtime"/"main"),npdm=read(assets/"runtime"/"main.npdm");
        require(nso.size()>4&&memcmp(nso.data(),"NSO0",4)==0,"Runtime NSO is invalid");
        require(npdm.size()>4&&memcmp(npdm.data(),"META",4)==0,"Runtime NPDM is invalid");
        auto ini=read(assets/"runtime"/"nx.ini");
        std::string settings(ini.begin(),ini.end());settings+="\nUI_LANG=ko\nTEX_HALF=1\n";
        o.runtime_nso=nso.data();o.runtime_nso_size=nso.size();o.npdm_template=npdm.data();o.npdm_size=npdm.size();
        o.nx_ini=settings.c_str();o.progress=progress;
        const auto pp=utf8(assets/"prompts"/(tid+".pxcpk")),mp=utf8(assets/"prompts"/(tid+".manual.pxcpk"));
        if(!px_prompts_load(&in.prompts,pp.c_str())){
            if(!px_prompts_prepare(&in.prompts,&in.g,err,sizeof err))o.prompts=&in.prompts;
            else std::cout<<"버튼 그림 패치 건너뜀: "<<err<<std::endl;
        }
        if(!px_prompts_load(&in.manual,mp.c_str())){
            if(!px_prompts_prepare(&in.manual,&in.g,err,sizeof err))o.manual=&in.manual;
            else std::cout<<"설명서 패치 건너뜀: "<<err<<std::endl;
        }
        auto cover=read(assets/"covers"/(tid+".jpg"),false);
        if(!cover.empty()){o.cover=cover.data();o.cover_size=cover.size();}
        std::array<std::vector<uint8_t>,PX_MAX_SPLASH> splash;
        for(int i=0;i<PX_MAX_SPLASH;i++){
            splash[i]=read(assets/"splash"/("splash_"+std::to_string(i+1)+".jpg"),false);
            if(splash[i].empty())break;
            o.splash[o.splash_count]=splash[i].data();o.splash_size[o.splash_count]=splash[i].size();++o.splash_count;
        }
        std::cout<<"대용량 텍스처 최적화 중..."<<std::endl;
        int count=0;progress(nullptr,2,0,0);
        const auto cache_utf8=utf8(cleanup.cache);
        if(px_texprep_game_at(&in.g,o.prompts,o.manual,cache_utf8.c_str(),progress,nullptr,nullptr,&count,err,sizeof err))throw std::runtime_error(err);
        std::vector<CacheFile> cachefiles;
        uint64_t cache_size=0;
        for(const auto &e:fs::directory_iterator(cleanup.cache)){
            if(e.is_regular_file()&&e.path().extension()==L".bc7"){
                cachefiles.push_back({e.path()});cache_size+=e.file_size();
            }
        }
        std::sort(cachefiles.begin(),cachefiles.end(),[](const CacheFile&a,const CacheFile&b){return a.path<b.path;});
        require(cachefiles.size()<=100000,"Too many texture cache files");
        std::string marker=std::to_string(count)+"\n";
        std::vector<px_vfile> vf(cachefiles.size()+1);
        for(size_t i=0;i<cachefiles.size();++i){
            const std::string name="texhalf/"+utf8(cachefiles[i].path.filename());
            require(name.size()<sizeof(vf[i].path),"Cache file name too long");
            memcpy(vf[i].path,name.c_str(),name.size()+1);
            vf[i].size=fs::file_size(cachefiles[i].path);vf[i].read=cache_read;vf[i].ctx=&cachefiles[i];
        }
        strcpy(vf.back().path,"texhalf/prepared.txt");vf.back().size=marker.size();vf.back().data=reinterpret_cast<const uint8_t*>(marker.data());
        o.extra_romfs=vf.data();o.extra_romfs_count=(int)vf.size();
        require(fs::space(out.parent_path()).available>in.a.nsp_estimate+cache_size,"Not enough free space for NSP");
        std::cout<<"최적화 캐시 "<<count<<"개 준비 완료. NSP 생성 중..."<<std::endl;
        const auto partial=utf8(cleanup.partial);
        if(px_convert(&in.g,&in.a,&o,partial.c_str(),err,sizeof err))throw std::runtime_error(err);
        {std::ifstream verify(cleanup.partial,std::ios::binary);char magic[4]{};verify.read(magic,4);require(verify&&memcmp(magic,"PFS0",4)==0,"NSP header verification failed");}
        require(MoveFileExW(cleanup.partial.c_str(),out.c_str(),MOVEFILE_WRITE_THROUGH)!=0,"Cannot finalize NSP; target may already exist");
        cleanup.partial.clear();
        std::cout<<"COMPLETE "<<utf8(out)<<std::endl;return 0;
    }catch(const std::exception&e){std::cerr<<"ERROR "<<e.what()<<std::endl;return 1;}
}
