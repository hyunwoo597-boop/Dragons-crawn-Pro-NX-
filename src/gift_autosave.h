#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { GS_IDLE,GS_WAIT,GS_START,GS_RUN,GS_DONE,GS_LOCATION,GS_BUSY,GS_ENGINE,GS_IO,GS_CHANGED,GS_TIMEOUT };
int gift_save_queue(void);
// Multi-item trade (format 11): up to 6 cell edits plus a gold change,
// applied inside one autosave. off is relative to the DATA slot base.
typedef struct {int data;unsigned off;uint8_t before[84],after[84];} gift_edit;
int gift_trade_queue(uint64_t id,int slot,const gift_edit *edits,int count,
                     uint32_t gold_before,uint32_t gold_after,uint64_t hash);
uint64_t gift_transfer_id(void);
int gift_save_state(void);
void gift_save_cancel(void);
uint64_t gift_save_expected(void);
int gift_save_slot(void);
// Same areas read by the inventory decoder. Never hash unrelated menu settings or save timestamps.
static inline uint64_t gift_inventory_hash(const uint8_t *bytes,int slot){
    if(slot<0||slot>=3)return 0;
    uint64_t h=1469598103934665603ULL;
    const uint8_t *base=bytes+slot*0xaf8d4;
    for(int i=-1;i<16;i++){
        const uint8_t *p=base+(i<0?0xc0:0xa648+i*0x21d0);
        for(int j=0;j<(i<0?500*84:9*852);j++)h=(h^p[j])*1099511628211ULL;
    }
    // Gold (slot offset 0xAF288, confirmed on device) is part of the
    // traded state, so it is part of the signature too.
    for(int j=0;j<4;j++)h=(h^base[0xaf288+j])*1099511628211ULL;
    return h;
}
#ifdef __cplusplus
}
#endif
