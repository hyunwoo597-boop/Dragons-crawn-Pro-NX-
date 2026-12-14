// Included in the updater's Switch implementation to share TLS, progress and status.
namespace fs = std::filesystem;
constexpr char kGame[] = "sdmc:/atmosphere/contents/01C9940004FC2000/romfs/game";
constexpr char kBaseSha[] = "c56e1fba9c25a3184e21b9499ad69aca610b7be711b396cbf3c06357f56f98b2";
constexpr char kBootSha[] = "68cd56006c4ab6a9d1a791c9ff8007104f3f3e52100734eca37386833ad4a79c";
constexpr char kPatchSha[] = "66862eee14af5ee47f525f95c547aded0f6631fd7a81338041459c79bf2edc85";
using File = std::unique_ptr<FILE, decltype(&std::fclose)>;
File Open(const fs::path& p, const char* mode) { return File(std::fopen(p.c_str(),mode),std::fclose); }

std::string FileHash(const fs::path& path) {
    auto f=Open(path,"rb");
    if (!f) return {};
    std::vector<unsigned char> buf(16384);
    mbedtls_sha256_context h;
    mbedtls_sha256_init(&h);
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
    mbedtls_sha256_starts(&h,0);
#else
    mbedtls_sha256_starts_ret(&h,0);
#endif
    while (size_t n=std::fread(buf.data(),1,buf.size(),f.get())) {
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
        mbedtls_sha256_update(&h,buf.data(),n);
#else
        mbedtls_sha256_update_ret(&h,buf.data(),n);
#endif
    }
    unsigned char digest[32];
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
    mbedtls_sha256_finish(&h,digest);
#else
    mbedtls_sha256_finish_ret(&h,digest);
#endif
    mbedtls_sha256_free(&h);
    return std::ferror(f.get()) ? std::string() : Hex(digest,32);
}

bool Rebuild102(gzFile in, FILE* base, const fs::path& stage) {
    char magic[8];
    uint32_t sizes[2];
    if (gzread(in,magic,8)!=8 || std::memcmp(magic,"PS4NX102",8) ||
        gzread(in,sizes,8)!=8 || sizes[0]!=31421552 || sizes[1]!=31421288) return false;
    std::vector<unsigned char> bytes(16384), delta(16384);
    auto out=Open(stage/"boot.bin","wb");
    if (!out) return false;
    for (uint32_t pos=0;pos<sizes[1];) {
        uint32_t from;
        unsigned n=std::min<unsigned>(bytes.size(),sizes[1]-pos);
        if (gzread(in,&from,4)!=4 || from>sizes[0]-n || std::fseek(base,from,SEEK_SET) ||
            std::fread(bytes.data(),1,n,base)!=n || gzread(in,delta.data(),n)!=int(n)) return false;
        for (unsigned i=0;i<n;++i) bytes[i]+=delta[i];
        if (std::fwrite(bytes.data(),1,n,out.get())!=n) return false;
        pos+=n;
    }
    if (std::fclose(out.release()) || FileHash(stage/"boot.bin")!=kBootSha) return false;
    for (const char* name : {"DRACRO_PATCH_CK.CPK","image.json","sce_sys/param.sfo","sce_discmap.plt",
                             "sce_discmap_patch.plt","sce_sys/about/right.sprx"}) {
        uint32_t remaining;
        if (gzread(in,&remaining,4)!=4 || remaining>8*1024*1024) return false;
        fs::path p=stage/name;
        std::error_code ec;
        fs::create_directories(p.parent_path(),ec);
        if (ec) return false;
        out=Open(p,"wb");
        if (!out) return false;
        while (remaining) {
            unsigned n=std::min<unsigned>(remaining,bytes.size());
            if (gzread(in,bytes.data(),n)!=int(n) || std::fwrite(bytes.data(),1,n,out.get())!=n) return false;
            remaining-=n;
        }
        if (std::fclose(out.release())) return false;
    }
    return gzread(in,magic,1)==0 && gzeof(in);
}

void GameUpdate102() {
    const fs::path root(kGame), parent=root.parent_path(), stage=parent/".ps4nx102-stage",
                   backup=parent/".ps4nx102-backup", patch=parent/".ps4nx102.gz";
    const fs::path base="romfs:/game/boot.bin";
    const std::string hash=FileHash(base);
    if (hash==kBootSha) { Finish(SELF_UPDATE_UP_TO_DATE,"CUSA10209 1.02"); return; }
    if (hash!=kBaseSha) { Finish(SELF_UPDATE_FAILED,"Requires installed CUSA10209 1.00"); return; }
    std::error_code ec;
    fs::create_directories(parent,ec);
    if (ec || fs::exists(backup,ec)) { Finish(SELF_UPDATE_FAILED,"Check SD card and restart"); return; }
    fs::remove_all(stage,ec);
    auto file=Open(patch,"wb");
    if (!file || ec) { Finish(SELF_UPDATE_FAILED,"Could not write to the SD card"); return; }
    state.store(SELF_UPDATE_DOWNLOADING);
    size_t count=0;
    std::string error;
    bool ok=Get(std::string(kRepo)+"updates/CUSA10209/1.02/update.gz",[](uint64_t){},
                [&](const unsigned char* p,size_t n){
                    count+=n;
                    percent.store(int(80*count/3964580));
                    return count<=3964580 && std::fwrite(p,1,n,file.get())==n;
                },&error);
    const bool closed=std::fclose(file.release())==0;
    if (!ok || !closed || count!=3964580 || FileHash(patch)!=kPatchSha) {
        fs::remove(patch,ec);
        Finish(SELF_UPDATE_FAILED,error.empty()?"The download was damaged; try again":error);
        return;
    }
    const bool existing=fs::exists(root,ec);
    if (!ec && existing) fs::copy(root,stage,fs::copy_options::recursive,ec);
    else if (!ec) fs::create_directory(stage,ec);
    auto source=Open(base,"rb");
    auto in=gzopen(patch.c_str(),"rb");
    ok=!ec && source && in && Rebuild102(in,source.get(),stage);
    if (in && gzclose(in)!=Z_OK) ok=false;
    fs::remove(patch,ec);
    if (!ok) { fs::remove_all(stage,ec); Finish(SELF_UPDATE_FAILED,"Could not prepare game data on SD"); return; }
    if (existing && std::rename(root.c_str(),backup.c_str())) {
        Finish(SELF_UPDATE_FAILED,"Could not replace game data on SD"); return;
    }
    if (std::rename(stage.c_str(),root.c_str())) {
        if (existing) std::rename(backup.c_str(),root.c_str());
        Finish(SELF_UPDATE_FAILED,"Could not replace game data on SD"); return;
    }
    if (existing) fs::remove_all(backup,ec);
    percent.store(100);
    Finish(SELF_UPDATE_DONE,"CUSA10209 1.02");
}
