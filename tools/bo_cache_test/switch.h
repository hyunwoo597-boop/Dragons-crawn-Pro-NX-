#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef uint32_t u32; typedef int32_t s32; typedef uint64_t u64; typedef uint32_t Result; typedef int Mutex; typedef uint32_t NvKind;
#define R_FAILED(r) ((r)!=0)
#define R_SUCCEEDED(r) ((r)==0)
enum { NvKind_Pitch=0, NvKind_Generic_16BX2=0xfe };
typedef struct { u32 handle; int has; void* p; u32 size; } NvMap; typedef struct { u32 id, value; } NvFence; typedef struct { int x; } NvAddressSpace; typedef struct {int num_entries;} NvGpuChannel;
typedef struct { u32 arch, big_page_size; } nvioctl_gpu_characteristics;
Result nvMapCreate(NvMap*,void*,u32,u32,NvKind,bool); void nvMapClose(NvMap*); Result nvMapLoadRemote(NvMap*,u32); u32 nvMapGetHandle(NvMap*); u32 nvMapGetId(NvMap*); u32 nvMapGetSize(NvMap*);
Result nvAddressSpaceMap(NvAddressSpace*,u32,bool,NvKind,u64*); Result nvAddressSpaceUnmap(NvAddressSpace*,u64); Result nvAddressSpaceCreate(NvAddressSpace*,u32); void nvAddressSpaceClose(NvAddressSpace*);
Result nvFenceWait(NvFence*,s32);
#define S(n) static inline Result n(void){return 0;}
S(nvInitialize) S(nvFenceInit) S(nvMapInit) S(nvGpuInit) S(nvGpuExit) S(nvMapExit) S(nvFenceExit) S(nvExit)
const nvioctl_gpu_characteristics* nvGpuGetCharacteristics(void);
static inline void mutexLock(Mutex*m){ if(*m) __builtin_trap(); *m=1; } static inline void mutexUnlock(Mutex*m){ *m=0; }
