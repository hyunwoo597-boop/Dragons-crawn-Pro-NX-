// Called from the existing town scene frame, never from the overlay or a network callback.
#include "gift_autosave.h"
extern int runtime_savedata_isolated(void) __attribute__((weak));
static atomic_int gs_status,gs_copy,gs_slot;
static _Atomic uint64_t gs_save,gs_hash,gs_deadline;
static uint64_t gs_saver,gs_owner;
static int gs_active;
static uint64_t gs_now(void){
    struct timespec ts={0};clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint64_t)ts.tv_sec*1000+ts.tv_nsec/1000000;
}
extern uint64_t gift_play_data(uint64_t save);
static _Atomic uint64_t gs_id;
static struct {int slot,count;uint64_t hash;uint32_t gold_before,gold_after;gift_edit edits[6];} transfer;
uint64_t gift_transfer_id(void){return atomic_load(&gs_id);}
int gift_trade_queue(uint64_t id,int slot,const gift_edit *edits,int count,
                     uint32_t gold_before,uint32_t gold_after,uint64_t hash){
    if(!id||slot<0||slot>2||count<0||count>6||!hash)return 0;
    if(gold_before>99999999u||gold_after>99999999u)return 0;
    for(int i=0;i<count;i++)
        if(edits[i].data<0||edits[i].data>2||edits[i].off<0xc0||edits[i].off>0xaf8d4-84)return 0;
    int s=atomic_load(&gs_status);
    if(s==GS_WAIT||s==GS_START||s==GS_RUN||!atomic_compare_exchange_strong(&gs_status,&s,GS_START))return 0;
    transfer.slot=slot;transfer.count=count;transfer.hash=hash;
    transfer.gold_before=gold_before;transfer.gold_after=gold_after;
    for(int i=0;i<count;i++)transfer.edits[i]=edits[i];
    atomic_store(&gs_id,id);atomic_store(&gs_deadline,gs_now()+8000);
    atomic_store(&gs_status,GS_WAIT);return 1;
}
int gift_save_queue(void){
    int s=atomic_load(&gs_status);
    if(s==GS_WAIT||s==GS_START||s==GS_RUN)return 0;
    atomic_store(&gs_deadline,gs_now()+8000);
    if(!atomic_compare_exchange_strong(&gs_status,&s,GS_START))return 0;
    atomic_store(&gs_id,0);atomic_store(&gs_status,GS_WAIT);return 1;
}
void gift_save_cancel(void){
    int s=GS_WAIT;atomic_compare_exchange_strong(&gs_status,&s,GS_IDLE);
}
int gift_save_state(void){
    int s=atomic_load(&gs_status);
    if(s==GS_WAIT&&gs_now()>atomic_load(&gs_deadline))atomic_compare_exchange_strong(&gs_status,&s,GS_TIMEOUT);
    return atomic_load(&gs_status);
}
uint64_t gift_save_expected(void){return atomic_load(&gs_hash);}
int gift_save_slot(void){return atomic_load(&gs_slot);}
static void gs_end(int s){
    printf("Party10: save state %d\n",s);
    atomic_store(&gs_status,s);
}
static void gift_save_copy(uint64_t src){
    int s=atomic_load(&gs_status);
    if((s==GS_START||s==GS_RUN)&&src==atomic_load(&gs_save))atomic_store(&gs_copy,1);
}
static void gift_save_frame(uint64_t scene){
    int s=atomic_load(&gs_status);
    if(s!=GS_WAIT&&s!=GS_RUN)return;
    uint64_t m=is_scene(scene)?scene_context(scene):0;
    if(s==GS_RUN){
        if(!m||m!=gs_owner||guest_u64(m+MANAGER_SAVE)!=atomic_load(&gs_save)||guest_u64(m+MANAGER_SAVER)!=gs_saver){
            gs_end(GS_CHANGED);return;
        }
        if(guest_u8(gs_saver+SAVER_ACT)){gs_active=1;return;}
        if(guest_i32(gs_saver+SAVER_ERROR)||guest_u8(gs_saver+SAVER_FAILED)){gs_end(GS_IO);return;}
        if(!gs_active&&!atomic_load(&gs_copy)){
            if(gs_now()>atomic_load(&gs_deadline))gs_end(GS_TIMEOUT);
            return;
        }
        gs_end(GS_DONE);return;
    }
    if(!atomic_compare_exchange_strong(&gs_status,&s,GS_START))return;
    if(gs_now()>atomic_load(&gs_deadline)){gs_end(GS_TIMEOUT);return;}
    if(!m||guest_i32(scene+HYDELAND_AREA_TYPE)!=HYDELAND_AREA_TOWN||
       (guest_i32(scene+HYDELAND_AREA_LOCATION)|8)!=9){gs_end(GS_LOCATION);return;}
    if(!hydeland_town_accepts_input(m)||boss_battle_session_active()||boss_battle_campaign_held()||
       (runtime_savedata_isolated&&runtime_savedata_isolated())||boss_battle_progress_save_state()!=BOSS_BATTLE_SAVE_IDLE){
        gs_end(GS_BUSY);return;
    }
    uint64_t save=guest_u64(m+MANAGER_SAVE),saver=guest_u64(m+MANAGER_SAVER);
    if(!save||!saver||!save_functions.commit||!save_functions.request||
       guest_i32(save+4)!=0x44534344||guest_u8(save+0x20eb14)>=3||guest_u8(save+0x20eb15)>=4){
        gs_end(GS_ENGINE);return;
    }
    if(guest_u8(saver+SAVER_ACT)){gs_end(GS_BUSY);return;}
    int slot=guest_u8(save+0x20eb14);
    gs_owner=m;gs_saver=saver;gs_active=0;
    atomic_store(&gs_slot,slot);atomic_store(&gs_save,save);atomic_store(&gs_copy,0);
    save_functions.commit(save);
    if(guest_u8(save+0x20eb14)!=slot){gs_end(GS_CHANGED);return;}
    // Resolve the live slot from the engine's own commit. Reject ambiguous or stale copies.
    uint8_t *bytes=(uint8_t*)(uintptr_t)save,*play=(uint8_t*)(uintptr_t)gift_play_data(save);
    uint8_t *current=bytes+slot*0xaf8d4;
    if(!play){gs_end(GS_ENGINE);return;}
    int header=-1;
    for(int h=8;h<=0x98;h+=4){
        if(!memcmp(current+h,play,0xaf8d4)){
            if(header>=0){gs_end(GS_ENGINE);return;}
            header=h;
        }
    }
    if(header<0){gs_end(GS_ENGINE);return;}
    int applied_edits=0;
    const int queued=gift_transfer_id()!=0;
    if(queued){
        // The hash pins the active slot (warehouse+bags+gold); every edit
        // additionally pins its exact before-bytes, in the slot copy and
        // in the live play copy when the edit targets the active DATA.
        if(slot!=transfer.slot||gift_inventory_hash(bytes,slot)!=transfer.hash){gs_end(GS_CHANGED);return;}
        uint8_t *dests[6];
        for(int i=0;i<transfer.count;i++){
            gift_edit *e=&transfer.edits[i];
            uint8_t *record=bytes+e->data*0xaf8d4+e->off;
            dests[i]=e->data==slot?play+e->off-header:record;
            if(!gift_cell_equal(dests[i],e->before)||!gift_cell_equal(record,e->before)){gs_end(GS_CHANGED);return;}
        }
        const int gold_edit=transfer.gold_before||transfer.gold_after;
        uint8_t *slot_gold=bytes+slot*0xaf8d4+0xaf288;
        uint8_t *play_gold=play+0xaf288-header;
        // Live memory keeps two linked gold copies; the second may sit at
        // play+0xAF288 (the cheat offset 0xAF238 is play_gold when the
        // commit header is 0x50). Edit every copy that holds the old value.
        uint8_t *play_gold2=play+0xaf288;
        uint32_t cur_gold;memcpy(&cur_gold,slot_gold,4);
        if(gold_edit&&cur_gold!=transfer.gold_before){gs_end(GS_CHANGED);return;}
        for(int i=0;i<transfer.count;i++){memcpy(dests[i],transfer.edits[i].after,84);applied_edits++;}
        if(gold_edit){
            memcpy(play_gold,&transfer.gold_after,4);
            uint32_t second;memcpy(&second,play_gold2,4);
            if(play_gold2!=play_gold&&second==transfer.gold_before)
                memcpy(play_gold2,&transfer.gold_after,4);
        }
        save_functions.commit(save);
        int ok=1;
        for(int i=0;i<transfer.count;i++){
            gift_edit *e=&transfer.edits[i];
            if(!gift_cell_equal(bytes+e->data*0xaf8d4+e->off,e->after))ok=0;
        }
        if(gold_edit){
            uint32_t after_gold;memcpy(&after_gold,slot_gold,4);
            if(after_gold!=transfer.gold_after)ok=0;
        }
        if(!ok){
            for(int i=0;i<transfer.count;i++)memcpy(dests[i],transfer.edits[i].before,84);
            if(gold_edit){
                memcpy(play_gold,&transfer.gold_before,4);
                uint32_t second;memcpy(&second,play_gold2,4);
                if(play_gold2!=play_gold&&second==transfer.gold_after)
                    memcpy(play_gold2,&transfer.gold_before,4);
            }
            save_functions.commit(save);gs_end(GS_CHANGED);return;
        }
    }
    atomic_store(&gs_hash,gift_inventory_hash((const uint8_t*)(uintptr_t)save,slot));
    if(!save_functions.request(saver)){
        // Roll the live copies back so a failed save request cannot leave
        // the swap half-applied in memory.
        if(queued&&(applied_edits||transfer.gold_before||transfer.gold_after)){
            for(int i=0;i<transfer.count;i++){
                gift_edit *e=&transfer.edits[i];
                uint8_t *record=bytes+e->data*0xaf8d4+e->off;
                memcpy(e->data==slot?play+e->off-header:record,e->before,84);
            }
            if(transfer.gold_before||transfer.gold_after){
                memcpy(play+0xaf288-header,&transfer.gold_before,4);
                uint32_t second;memcpy(&second,play+0xaf288,4);
                if(play+0xaf288!=play+0xaf288-header&&second==transfer.gold_after)
                    memcpy(play+0xaf288,&transfer.gold_before,4);
            }
            save_functions.commit(save);
        }
        gs_end(GS_IO);return;
    }
    gs_active=guest_u8(saver+SAVER_ACT)!=0;
    atomic_store(&gs_deadline,gs_now()+8000);
    atomic_store(&gs_status,GS_RUN);
}
