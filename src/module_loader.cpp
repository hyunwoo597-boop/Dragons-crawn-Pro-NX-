// 게임 모듈(ELF 공유 객체)을 실행 메모리에 올린다.
#include <cstdio>
#include <cstring>
#include <elf.h>
#include <vector>
#include <string>
#include "module_loader.hpp"
uintptr_t ob_module_base;
#ifdef __SWITCH__
#include <switch.h>
#include <malloc.h>
static Jit g_jit;
#else
#include <sys/mman.h>
#endif
#ifdef __aarch64__
enum { R_ABS = 257, R_GLOB = 1025, R_JUMP = 1026, R_REL = 1027 };
#else
enum { R_ABS = 1, R_GLOB = 6, R_JUMP = 7, R_REL = 8 };
#endif
extern const ObImport ob_imports[]; extern const size_t ob_import_count;
static void* find_import(const char* n) {
    for (size_t i = 0; i < ob_import_count; i++) if (!strcmp(ob_imports[i].name, n)) return ob_imports[i].addr;
    return nullptr;
}
void* ob_find_import(const char* n) { return find_import(n); }
const ObModule* ob_load_module(const char* path, std::string& err) {
    FILE* f = fopen(path, "rb"); if (!f) { err = "게임 모듈 파일이 없습니다"; return nullptr; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> b(n > 0 ? n : 0); size_t got = fread(b.data(), 1, b.size(), f); fclose(f);
    auto* e = (const Elf64_Ehdr*)b.data();
    if (got != b.size() || b.size() < sizeof *e || memcmp(e->e_ident, ELFMAG, 4) || e->e_type != ET_DYN) { err = "게임 모듈 파일이 손상됐습니다"; return nullptr; }
    auto* ph = (const Elf64_Phdr*)(b.data() + e->e_phoff); uint64_t span = 0; const Elf64_Phdr* dyn = nullptr;
    for (int i = 0; i < e->e_phnum; i++) { if (ph[i].p_type == PT_LOAD && ph[i].p_vaddr + ph[i].p_memsz > span) span = ph[i].p_vaddr + ph[i].p_memsz; if (ph[i].p_type == PT_DYNAMIC) dyn = &ph[i]; }
    span = (span + 0xFFFF) & ~0xFFFFull; uint8_t *rw, *rx;
#ifdef __SWITCH__
    Result rc = jitCreate(&g_jit, span); if (R_FAILED(rc)) { char t[96]; snprintf(t, sizeof t, "실행 메모리 확보 실패 (0x%x)", rc); err = t; return nullptr; }
    rc = jitTransitionToWritable(&g_jit); if (R_FAILED(rc)) { char t[96]; snprintf(t, sizeof t, "실행 메모리 쓰기 전환 실패 (0x%x)", rc); err = t; return nullptr; }
    rw = (uint8_t*)jitGetRwAddr(&g_jit); rx = (uint8_t*)jitGetRxAddr(&g_jit);
#else
    rw = rx = (uint8_t*)mmap(nullptr, span, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    ob_module_base = (uintptr_t)rx;
#endif
    memset(rw, 0, span);
    for (int i = 0; i < e->e_phnum; i++) if (ph[i].p_type == PT_LOAD) memcpy(rw + ph[i].p_vaddr, b.data() + ph[i].p_offset, ph[i].p_filesz);
    const Elf64_Sym* sym = nullptr; const char* str = nullptr; uint64_t rela = 0, relasz = 0, jmp = 0, jmpsz = 0; const uint32_t* hash = nullptr;
    for (auto* d = (const Elf64_Dyn*)(rw + dyn->p_vaddr); d->d_tag != DT_NULL; d++) switch (d->d_tag) {
        case DT_SYMTAB: sym = (const Elf64_Sym*)(rw + d->d_un.d_ptr); break; case DT_STRTAB: str = (const char*)rw + d->d_un.d_ptr; break;
        case DT_RELA: rela = d->d_un.d_ptr; break; case DT_RELASZ: relasz = d->d_un.d_val; break;
        case DT_JMPREL: jmp = d->d_un.d_ptr; break; case DT_PLTRELSZ: jmpsz = d->d_un.d_val; break; case DT_HASH: hash = (const uint32_t*)(rw + d->d_un.d_ptr); break; }
    size_t applied = 0;
    auto apply = [&](uint64_t at, uint64_t size) {
        auto* r = (const Elf64_Rela*)(rw + at);
        for (uint64_t i = 0; i < size / sizeof *r; i++) {
            uint64_t v; int t = ELF64_R_TYPE(r[i].r_info); const Elf64_Sym& s = sym[ELF64_R_SYM(r[i].r_info)];
            if (t == R_REL) v = (uint64_t)rx + r[i].r_addend;
            else if (t == R_ABS || t == R_GLOB || t == R_JUMP) {
                uint64_t a = s.st_shndx ? (uint64_t)rx + s.st_value : (uint64_t)find_import(str + s.st_name);
                if (!a) { err = std::string("모듈이 찾는 기능이 엔진에 없습니다: ") + (str + s.st_name); return false; }
                v = a + (t == R_JUMP ? 0 : r[i].r_addend);
            } else { err = "모르는 재배치 " + std::to_string(t); return false; }
            memcpy(rw + r[i].r_offset, &v, 8); applied++;
        }
        return true;
    };
    if (!apply(rela, relasz) || !apply(jmp, jmpsz)) return nullptr;
    const ObModule* m = nullptr;
    if (hash) for (uint32_t i = 0; i < hash[1]; i++) if (sym[i].st_shndx && !strcmp(str + sym[i].st_name, "ob_module")) m = (const ObModule*)(rx + sym[i].st_value);
#ifdef __SWITCH__
    rc = jitTransitionToExecutable(&g_jit); if (R_FAILED(rc)) { char t[96]; snprintf(t, sizeof t, "실행 전환 실패 (0x%x)", rc); err = t; return nullptr; }
#endif
    if (!m || memcmp(m->magic, "OB64KRM", 8) || m->version != OB_MODULE_VERSION) { err = "게임 모듈과 엔진 버전이 다릅니다"; return nullptr; }
    printf("[module] %s span=%lluKB reloc=%zu rx=%p\n", path, (unsigned long long)span >> 10, applied, (void*)rx);
    return m;
}
