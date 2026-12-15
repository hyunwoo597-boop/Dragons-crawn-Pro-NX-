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
// Option entries are 8 bytes; bytes +2..+3 of each entry are padding the
// game fills with garbage on save (party_store.inl same() already masks
// them). Hash them as zero, or the live hash and the saved-file hash
// disagree and trade verification stops with "저장 결과 불일치".
// Non-equipment bag cells (p[76]!=0: item/skill slots) have their
// p[79] rewritten by the game on every save (observed 0/1/2 cycling
// across three consecutive saves while everything else stayed put),
// so the live-commit hash never matched the saved file and the trade
// window would not open. Mask p[79] for those cells only; equipment
// cells (p[76]==0, the only tradeable kind) keep p[79] hashed.
// Cell equality with the same masks (live records may carry different
// padding garbage than the file copy of the same cell).
static inline int gift_cell_equal(const uint8_t *a,const uint8_t *b){
    for(int j=0;j<84;j++){
        if(j<64&&(j%8==2||j%8==3))continue;
        if(j==79&&a[76]!=0&&b[76]!=0)continue;
        if(a[j]!=b[j])return 0;
    }
    return 1;
}
static inline uint64_t gift_hash_cell(uint64_t h,const uint8_t *p){
    for(int j=0;j<84;j++){
        uint8_t b=(j<64&&(j%8==2||j%8==3))?0:p[j];
        if(j==79&&p[76]!=0)b=0;
        h=(h^b)*1099511628211ULL;
    }
    return h;
}
static inline uint64_t gift_inventory_hash(const uint8_t *bytes,int slot){
    if(slot<0||slot>=3)return 0;
    uint64_t h=1469598103934665603ULL;
    const uint8_t *base=bytes+slot*0xaf8d4;
    // Warehouse: 500 contiguous 84-byte cells.
    for(int cell=0;cell<500;cell++)h=gift_hash_cell(h,base+0xc0+cell*84);
    // Character bags: 16 characters x 9 bags; a bag is 10 cells plus a
    // 12-byte trailer (capacity), hashed as-is.
    for(int i=0;i<16;i++){
        const uint8_t *bags=base+0xa648+i*0x21d0;
        for(int bag=0;bag<9;bag++){
            const uint8_t *p=bags+bag*852;
            for(int cell=0;cell<10;cell++)h=gift_hash_cell(h,p+cell*84);
            for(int j=840;j<852;j++)h=(h^p[j])*1099511628211ULL;
        }
    }
    // Gold (slot offset 0xAF288, confirmed on device) is part of the
    // traded state, so it is part of the signature too.
    for(int j=0;j<4;j++)h=(h^base[0xaf288+j])*1099511628211ULL;
    return h;
}
#ifdef __cplusplus
}
#endif
