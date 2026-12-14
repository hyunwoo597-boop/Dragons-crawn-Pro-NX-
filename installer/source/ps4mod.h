/* Plaintext PS4 SELF/ELF module parsing: port of scripts/ps4_module.py. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define PX_PT_LOAD 1
#define PX_PT_DYNAMIC 2
#define PX_PT_TLS 7
#define PX_PT_SCE_DYNLIBDATA 0x61000000u
#define PX_PT_SCE_PROCPARAM 0x61000001u
#define PX_PT_SCE_RELRO 0x61000010u
#define PX_MAX_IMAGE (512u * 1024u * 1024u)

typedef struct { uint32_t type, flags; uint64_t offset, vaddr, paddr, filesz, memsz, align; } px_phdr;

/* identity: "NID#library#version#module" collapsed: nid, library name, library version, module name */
typedef struct {
    char name[160];
    uint8_t type, binding;
    uint16_t section;
    uint64_t value, size;
    int has_identity;
    char nid[16];
    char lib[64];
    uint32_t lib_ver;
    char mod[64];
} px_sym;

typedef struct { uint64_t target; uint32_t kind, sym; int64_t addend; } px_reloc;

typedef struct { uint64_t tag, value; } px_dyn;

typedef struct {
    uint8_t *elf;      /* reconstructed ELF file image */
    size_t elf_size;
    uint64_t entry;
    px_phdr *ph;
    int phnum;
    px_dyn *dyn;
    int dyn_count;
    px_sym *syms;
    int sym_count;
    px_reloc *relocs;
    int reloc_count;
    char needed[32][64];
    int needed_count;
    uint8_t sha256[32];
} px_module;

int px_module_load(px_module *m, const uint8_t *data, size_t size, char *err, size_t errsz);
void px_module_free(px_module *m);
uint64_t px_module_tag(const px_module *m, uint64_t tag, uint64_t fallback);
const px_phdr *px_module_find_ph(const px_module *m, uint32_t type);
/* PS4 NID for a symbol name. out: 12 bytes */
void px_nid(const char *name, char out[12]);
