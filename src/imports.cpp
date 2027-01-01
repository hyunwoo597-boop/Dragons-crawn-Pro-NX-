// 게임 모듈이 쓰는 엔진 기능 목록 (자동 생성)
#include <cstddef>
#include "module_loader.hpp"
extern const ObImport game_imports[]; extern const size_t game_import_count;
extern "C" {
extern char I___osContRamRead_recomp __asm__("__osContRamRead_recomp");
extern char I___osContRamWrite_recomp __asm__("__osContRamWrite_recomp");
extern char I___osPfsGetStatus_recomp __asm__("__osPfsGetStatus_recomp");
extern char I___osSetFpcCsr_recomp __asm__("__osSetFpcCsr_recomp");
extern char I___osViSwapContext_recomp __asm__("__osViSwapContext_recomp");
extern char I_cache_instruction __asm__("cache_instruction");
extern char I_cop0_read __asm__("cop0_read");
extern char I_cop0_status_read __asm__("cop0_status_read");
extern char I_cop0_status_write __asm__("cop0_status_write");
extern char I_cop0_write __asm__("cop0_write");
extern char I_dmem __asm__("dmem");
extern char I_do_break __asm__("do_break");
extern char I_eret __asm__("eret");
extern char I_get_function __asm__("get_function");
extern char I_memset __asm__("memset");
extern char I_ob_fegetround __asm__("ob_fegetround");
extern char I_ob_fesetround __asm__("ob_fesetround");
extern char I_ob_idle_park __asm__("ob_idle_park");
extern char I_ob_thread_park __asm__("ob_thread_park");
extern char I_ob_preempt __asm__("ob_preempt");
extern char I_osAiGetLength_recomp __asm__("osAiGetLength_recomp");
extern char I_osAiGetStatus_recomp __asm__("osAiGetStatus_recomp");
extern char I_osAiSetFrequency_recomp __asm__("osAiSetFrequency_recomp");
extern char I_osAiSetNextBuffer_recomp __asm__("osAiSetNextBuffer_recomp");
extern char I_osCartRomInit_recomp __asm__("osCartRomInit_recomp");
extern char I_osContGetQuery_recomp __asm__("osContGetQuery_recomp");
extern char I_osContGetReadData_recomp __asm__("osContGetReadData_recomp");
extern char I_osContInit_recomp __asm__("osContInit_recomp");
extern char I_osContStartQuery_recomp __asm__("osContStartQuery_recomp");
extern char I_osContStartReadData_recomp __asm__("osContStartReadData_recomp");
extern char I_osCreateMesgQueue_recomp __asm__("osCreateMesgQueue_recomp");
extern char I_osCreatePiManager_recomp __asm__("osCreatePiManager_recomp");
extern char I_osCreateThread_recomp __asm__("osCreateThread_recomp");
extern char I_osCreateViManager_recomp __asm__("osCreateViManager_recomp");
extern char I_osDpSetNextBuffer_recomp __asm__("osDpSetNextBuffer_recomp");
extern char I_osGetCount_recomp __asm__("osGetCount_recomp");
extern char I_osGetThreadPri_recomp __asm__("osGetThreadPri_recomp");
extern char I_osGetTime_recomp __asm__("osGetTime_recomp");
extern char I_osInitialize_recomp __asm__("osInitialize_recomp");
extern char I_osJamMesg_recomp __asm__("osJamMesg_recomp");
extern char I_osRecvMesg_recomp __asm__("osRecvMesg_recomp");
extern char I_osSendMesg_recomp __asm__("osSendMesg_recomp");
extern char I_osSetEventMesg_recomp __asm__("osSetEventMesg_recomp");
extern char I_osSetIntMask_recomp __asm__("osSetIntMask_recomp");
extern char I_osSetThreadPri_recomp __asm__("osSetThreadPri_recomp");
extern char I_osSetTime_recomp __asm__("osSetTime_recomp");
extern char I_osSetTimer_recomp __asm__("osSetTimer_recomp");
extern char I_osSpGetStatus_recomp __asm__("osSpGetStatus_recomp");
extern char I_osSpTaskLoad_recomp __asm__("osSpTaskLoad_recomp");
extern char I_osSpTaskStartGo_recomp __asm__("osSpTaskStartGo_recomp");
extern char I_osSpTaskYield_recomp __asm__("osSpTaskYield_recomp");
extern char I_osSpTaskYielded_recomp __asm__("osSpTaskYielded_recomp");
extern char I_osStartThread_recomp __asm__("osStartThread_recomp");
extern char I_osViBlack_recomp __asm__("osViBlack_recomp");
extern char I_osViGetCurrentFramebuffer_recomp __asm__("osViGetCurrentFramebuffer_recomp");
extern char I_osViGetNextFramebuffer_recomp __asm__("osViGetNextFramebuffer_recomp");
extern char I_osViSetEvent_recomp __asm__("osViSetEvent_recomp");
extern char I_osViSetMode_recomp __asm__("osViSetMode_recomp");
extern char I_osViSetSpecialFeatures_recomp __asm__("osViSetSpecialFeatures_recomp");
extern char I_osViSwapBuffer_recomp __asm__("osViSwapBuffer_recomp");
extern char I_osVirtualToPhysical_recomp __asm__("osVirtualToPhysical_recomp");
extern char I_pause_self __asm__("pause_self");
extern char I_printf __asm__("printf");
extern char I_recomp_trace_entry __asm__("recomp_trace_entry");
extern char I_recomp_trace_entry_active __asm__("recomp_trace_entry_active");
extern char I_recomp_trace_return __asm__("recomp_trace_return");
extern char I_recomp_trace_return_active __asm__("recomp_trace_return_active");
extern char I_switch_error __asm__("switch_error");
extern char I_tlb_instruction __asm__("tlb_instruction");
extern char I_yield_self __asm__("ob_yield_self");  // 횟수를 세고 yield_self로
extern char I_osPiStartDma_recomp __asm__("osPiStartDma_recomp");
extern char I_osEPiStartDma_recomp __asm__("osEPiStartDma_recomp");
extern char I_osEPiReadIo_recomp __asm__("osEPiReadIo_recomp");
extern char I_osEepromProbe_recomp __asm__("osEepromProbe_recomp");
extern char I_osEepromRead_recomp __asm__("osEepromRead_recomp");
extern char I_osEepromWrite_recomp __asm__("osEepromWrite_recomp");
extern char I_osEepromLongRead_recomp __asm__("osEepromLongRead_recomp");
extern char I_osEepromLongWrite_recomp __asm__("osEepromLongWrite_recomp");
extern char I_osInvalDCache_recomp __asm__("osInvalDCache_recomp");
extern char I_osInvalICache_recomp __asm__("osInvalICache_recomp");
extern char I_osWritebackDCache_recomp __asm__("osWritebackDCache_recomp");
extern char I_osWritebackDCacheAll_recomp __asm__("osWritebackDCacheAll_recomp");
extern char I_osStopThread_recomp __asm__("osStopThread_recomp");
extern char I_osYieldThread_recomp __asm__("osYieldThread_recomp");
extern char I_osGetThreadId_recomp __asm__("osGetThreadId_recomp");
extern char I_osDestroyThread_recomp __asm__("osDestroyThread_recomp");
extern char I_osStopTimer_recomp __asm__("osStopTimer_recomp");
extern char I_osViSetXScale_recomp __asm__("osViSetXScale_recomp");
extern char I_osViSetYScale_recomp __asm__("osViSetYScale_recomp");
extern char I_osViRepeatLine_recomp __asm__("osViRepeatLine_recomp");
extern char I_osMotorInit_recomp __asm__("osMotorInit_recomp");
extern char I___osMotorAccess_recomp __asm__("__osMotorAccess_recomp");
extern char I_osMotorStart_recomp __asm__("osMotorStart_recomp");
extern char I_osMotorStop_recomp __asm__("osMotorStop_recomp");
extern char I_osGetMemSize_recomp __asm__("osGetMemSize_recomp");
extern char I_osSetCount_recomp __asm__("osSetCount_recomp");
extern char I_osPiGetStatus_recomp __asm__("osPiGetStatus_recomp");
extern char I_osDpGetStatus_recomp __asm__("osDpGetStatus_recomp");
extern char I_osDpSetStatus_recomp __asm__("osDpSetStatus_recomp");
extern char I_osContReset_recomp __asm__("osContReset_recomp");
extern char I_osContSetCh_recomp __asm__("osContSetCh_recomp");
extern char I_osPfsInitPak_recomp __asm__("osPfsInitPak_recomp");
}
extern const ObImport ob_imports[] = {
    {"osPiStartDma_recomp", (void*)&I_osPiStartDma_recomp},
    {"osEPiStartDma_recomp", (void*)&I_osEPiStartDma_recomp},
    {"osEPiReadIo_recomp", (void*)&I_osEPiReadIo_recomp},
    {"osEepromProbe_recomp", (void*)&I_osEepromProbe_recomp},
    {"osEepromRead_recomp", (void*)&I_osEepromRead_recomp},
    {"osEepromWrite_recomp", (void*)&I_osEepromWrite_recomp},
    {"osEepromLongRead_recomp", (void*)&I_osEepromLongRead_recomp},
    {"osEepromLongWrite_recomp", (void*)&I_osEepromLongWrite_recomp},
    {"osInvalDCache_recomp", (void*)&I_osInvalDCache_recomp},
    {"osInvalICache_recomp", (void*)&I_osInvalICache_recomp},
    {"osWritebackDCache_recomp", (void*)&I_osWritebackDCache_recomp},
    {"osWritebackDCacheAll_recomp", (void*)&I_osWritebackDCacheAll_recomp},
    {"osStopThread_recomp", (void*)&I_osStopThread_recomp},
    {"osYieldThread_recomp", (void*)&I_osYieldThread_recomp},
    {"osGetThreadId_recomp", (void*)&I_osGetThreadId_recomp},
    {"osDestroyThread_recomp", (void*)&I_osDestroyThread_recomp},
    {"osStopTimer_recomp", (void*)&I_osStopTimer_recomp},
    {"osViSetXScale_recomp", (void*)&I_osViSetXScale_recomp},
    {"osViSetYScale_recomp", (void*)&I_osViSetYScale_recomp},
    {"osViRepeatLine_recomp", (void*)&I_osViRepeatLine_recomp},
    {"osMotorInit_recomp", (void*)&I_osMotorInit_recomp},
    {"__osMotorAccess_recomp", (void*)&I___osMotorAccess_recomp},
    {"osMotorStart_recomp", (void*)&I_osMotorStart_recomp},
    {"osMotorStop_recomp", (void*)&I_osMotorStop_recomp},
    {"osGetMemSize_recomp", (void*)&I_osGetMemSize_recomp},
    {"osSetCount_recomp", (void*)&I_osSetCount_recomp},
    {"osPiGetStatus_recomp", (void*)&I_osPiGetStatus_recomp},
    {"osDpGetStatus_recomp", (void*)&I_osDpGetStatus_recomp},
    {"osDpSetStatus_recomp", (void*)&I_osDpSetStatus_recomp},
    {"osContReset_recomp", (void*)&I_osContReset_recomp},
    {"osContSetCh_recomp", (void*)&I_osContSetCh_recomp},
    {"osPfsInitPak_recomp", (void*)&I_osPfsInitPak_recomp},
    {"__osContRamRead_recomp", (void*)&I___osContRamRead_recomp},
    {"__osContRamWrite_recomp", (void*)&I___osContRamWrite_recomp},
    {"__osPfsGetStatus_recomp", (void*)&I___osPfsGetStatus_recomp},
    {"__osSetFpcCsr_recomp", (void*)&I___osSetFpcCsr_recomp},
    {"__osViSwapContext_recomp", (void*)&I___osViSwapContext_recomp},
    {"cache_instruction", (void*)&I_cache_instruction},
    {"cop0_read", (void*)&I_cop0_read},
    {"cop0_status_read", (void*)&I_cop0_status_read},
    {"cop0_status_write", (void*)&I_cop0_status_write},
    {"cop0_write", (void*)&I_cop0_write},
    {"dmem", (void*)&I_dmem},
    {"do_break", (void*)&I_do_break},
    {"eret", (void*)&I_eret},
    {"get_function", (void*)&I_get_function},
    {"memset", (void*)&I_memset},
    {"ob_fegetround", (void*)&I_ob_fegetround},
    {"ob_fesetround", (void*)&I_ob_fesetround},
    {"ob_idle_park", (void*)&I_ob_idle_park},
    {"ob_thread_park", (void*)&I_ob_thread_park},
    {"ob_preempt", (void*)&I_ob_preempt},
    {"osAiGetLength_recomp", (void*)&I_osAiGetLength_recomp},
    {"osAiGetStatus_recomp", (void*)&I_osAiGetStatus_recomp},
    {"osAiSetFrequency_recomp", (void*)&I_osAiSetFrequency_recomp},
    {"osAiSetNextBuffer_recomp", (void*)&I_osAiSetNextBuffer_recomp},
    {"osCartRomInit_recomp", (void*)&I_osCartRomInit_recomp},
    {"osContGetQuery_recomp", (void*)&I_osContGetQuery_recomp},
    {"osContGetReadData_recomp", (void*)&I_osContGetReadData_recomp},
    {"osContInit_recomp", (void*)&I_osContInit_recomp},
    {"osContStartQuery_recomp", (void*)&I_osContStartQuery_recomp},
    {"osContStartReadData_recomp", (void*)&I_osContStartReadData_recomp},
    {"osCreateMesgQueue_recomp", (void*)&I_osCreateMesgQueue_recomp},
    {"osCreatePiManager_recomp", (void*)&I_osCreatePiManager_recomp},
    {"osCreateThread_recomp", (void*)&I_osCreateThread_recomp},
    {"osCreateViManager_recomp", (void*)&I_osCreateViManager_recomp},
    {"osDpSetNextBuffer_recomp", (void*)&I_osDpSetNextBuffer_recomp},
    {"osGetCount_recomp", (void*)&I_osGetCount_recomp},
    {"osGetThreadPri_recomp", (void*)&I_osGetThreadPri_recomp},
    {"osGetTime_recomp", (void*)&I_osGetTime_recomp},
    {"osInitialize_recomp", (void*)&I_osInitialize_recomp},
    {"osJamMesg_recomp", (void*)&I_osJamMesg_recomp},
    {"osRecvMesg_recomp", (void*)&I_osRecvMesg_recomp},
    {"osSendMesg_recomp", (void*)&I_osSendMesg_recomp},
    {"osSetEventMesg_recomp", (void*)&I_osSetEventMesg_recomp},
    {"osSetIntMask_recomp", (void*)&I_osSetIntMask_recomp},
    {"osSetThreadPri_recomp", (void*)&I_osSetThreadPri_recomp},
    {"osSetTime_recomp", (void*)&I_osSetTime_recomp},
    {"osSetTimer_recomp", (void*)&I_osSetTimer_recomp},
    {"osSpGetStatus_recomp", (void*)&I_osSpGetStatus_recomp},
    {"osSpTaskLoad_recomp", (void*)&I_osSpTaskLoad_recomp},
    {"osSpTaskStartGo_recomp", (void*)&I_osSpTaskStartGo_recomp},
    {"osSpTaskYield_recomp", (void*)&I_osSpTaskYield_recomp},
    {"osSpTaskYielded_recomp", (void*)&I_osSpTaskYielded_recomp},
    {"osStartThread_recomp", (void*)&I_osStartThread_recomp},
    {"osViBlack_recomp", (void*)&I_osViBlack_recomp},
    {"osViGetCurrentFramebuffer_recomp", (void*)&I_osViGetCurrentFramebuffer_recomp},
    {"osViGetNextFramebuffer_recomp", (void*)&I_osViGetNextFramebuffer_recomp},
    {"osViSetEvent_recomp", (void*)&I_osViSetEvent_recomp},
    {"osViSetMode_recomp", (void*)&I_osViSetMode_recomp},
    {"osViSetSpecialFeatures_recomp", (void*)&I_osViSetSpecialFeatures_recomp},
    {"osViSwapBuffer_recomp", (void*)&I_osViSwapBuffer_recomp},
    {"osVirtualToPhysical_recomp", (void*)&I_osVirtualToPhysical_recomp},
    {"pause_self", (void*)&I_pause_self},
    {"printf", (void*)&I_printf},
    {"recomp_trace_entry", (void*)&I_recomp_trace_entry},
    {"recomp_trace_entry_active", (void*)&I_recomp_trace_entry_active},
    {"recomp_trace_return", (void*)&I_recomp_trace_return},
    {"recomp_trace_return_active", (void*)&I_recomp_trace_return_active},
    {"switch_error", (void*)&I_switch_error},
    {"tlb_instruction", (void*)&I_tlb_instruction},
    {"yield_self", (void*)&I_yield_self},
};
extern const size_t ob_import_count = sizeof(ob_imports) / sizeof(ob_imports[0]);
