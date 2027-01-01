#!/usr/bin/env python3
"""런타임에 박혀 있는 오우거배틀 주소를 게임마다 고를 수 있게 바꾼다 (값은 games/*/game.cpp). 인자: 런타임 폴더"""
import sys,os
rt=sys.argv[1]
def sub(p,prs):
    p=os.path.join(rt,p); s=open(p,encoding='utf-8',errors='surrogateescape').read()
    if 'ob_game_' in s: return
    for a,b in prs:
        if a not in s: sys.exit('fixup_game: %s 에서 못 찾음: %r'%(p,a[:70]))
        s=s.replace(a,b)
    open(p,'w',encoding='utf-8',errors='surrogateescape').write(s)
sub('librecomp/src/overlays.cpp',[
 ('static constexpr int32_t kFirstStreamedRamAddr = (int32_t)0x800DFD70;','extern const uint32_t ob_game_main_lo, ob_game_main_hi, ob_game_stub_lo, ob_game_stub_hi;'),
 ('if ((int32_t)section.ram_addr < kFirstStreamedRamAddr) {','if ((uint32_t)section.ram_addr >= ob_game_main_lo && (uint32_t)section.ram_addr < ob_game_main_hi) {'),
 ('if ((a >= 0x80169D70 && a < 0x80400000) || (a >= 0x84000000 && a < 0x84200000)) {','if (a >= ob_game_stub_lo && a < ob_game_stub_hi) {')])
sub('librecomp/src/recomp.cpp',[
 ('void init(uint8_t* rdram, recomp_context* ctx, gpr entrypoint) {','extern const uint32_t ob_game_main_size;\nvoid init(uint8_t* rdram, recomp_context* ctx, gpr entrypoint) {'),
 ('load_overlays(0x1000, (int32_t)entrypoint, 0x3E1B0);','load_overlays(0x1000, (int32_t)entrypoint, ob_game_main_size);'),
 ('static void start_external_message_drainer(uint8_t* rdram) {\n','extern const bool ob_game_drainer;\nstatic void start_external_message_drainer(uint8_t* rdram) {\n    if (!ob_game_drainer) return;   // 쉬는 스레드가 바깥 메시지를 나른다. 둘이 나르면 두 스레드가 한꺼번에 움직인다\n')])
sub('librecomp/src/pi.cpp',[
 ('void init_pi_manager(uint8_t* rdram) {\n','extern const uint32_t ob_game_pi_dev, ob_game_pi_queue;\nvoid init_pi_manager(uint8_t* rdram) {\n    if (!ob_game_pi_dev) return;   // 이 게임은 롬 읽기를 모두 엔진 함수로 한다\n'),
 ('(gpr)(int32_t)0x800AA1C0)','(gpr)(int32_t)ob_game_pi_dev)'),('(gpr)(int32_t)0x800AA1C8)','(gpr)(int32_t)ob_game_pi_queue)')])
print('fixup_game 됨')
