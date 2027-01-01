#!/usr/bin/env python3
"""런타임에 박혀 있는 오우거배틀 주소를 게임마다 고를 수 있게 바꾼다 (값은 games/*/game.cpp). 인자: 런타임 폴더"""
import sys,os
rt=sys.argv[1]
def sub(p,prs,mark='ob_game_'):
    p=os.path.join(rt,p); s=open(p,encoding='utf-8',errors='surrogateescape').read()
    if mark in s: return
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
# 바깥 메시지가 쌓여 있는지 빨리 알 수 있게 센다 (반복문에서 끼어들 때 본다)
sub('ultramodern/src/mesgqueue.cpp',[
 ('std::bitset<32> requeue_enabled;','std::bitset<32> requeue_enabled; // ob_game_\nstd::atomic<int> ob_ext_pending{0};\nvoid dequeue_external_messages(uint8_t* rdram);\nextern "C" void ob_preempt_now(uint8_t* rdram) { dequeue_external_messages(rdram); ultramodern::check_running_queue(rdram); }'),
 ('    external_messages.enqueue({mq, msg, jam, requeue_enabled','    ob_ext_pending++; external_messages.enqueue({mq, msg, jam, requeue_enabled'),
 ('    external_messages.enqueue({mq, msg, jam, requeue_if_blocked});','    ob_ext_pending++; external_messages.enqueue({mq, msg, jam, requeue_if_blocked});'),
 ('external_messages.try_dequeue(to_send)) {\n','external_messages.try_dequeue(to_send)) {\n        ob_ext_pending--;\n'),
 ('        external_messages.enqueue(cur_mesg);','        ob_ext_pending++; external_messages.enqueue(cur_mesg);'),
 ('    external_messages.wait_dequeue(to_send);\n','    external_messages.wait_dequeue(to_send); ob_ext_pending--;\n'),
 ('std::chrono::milliseconds{millis})) {\n','std::chrono::milliseconds{millis})) {\n        ob_ext_pending--;\n'),
 ('external_messages.enqueue(to_send);','{ ob_ext_pending++; external_messages.enqueue(to_send); }')])
# 받는 줄이 꽉 차서 못 넣은 메시지는 따로 들고 있다가 다시 넣는다. 바깥 줄에 되돌려 놓으면 그것만 끝없이 꺼냈다 넣느라 다른 소식(화면 신호)이 들어오지 못한다
sub('ultramodern/src/mesgqueue.cpp',[
 ('void dequeue_external_messages(RDRAM_ARG1) {\n','static std::vector<QueuedMessage> ob_held;    // 게임 스레드는 한 번에 하나만 움직이므로 잠그지 않는다\nstatic void ob_retry_held(RDRAM_ARG1) { for (size_t i = 0; i < ob_held.size();) { if (do_send(PASS_RDRAM ob_held[i].mq, ob_held[i].mesg, ob_held[i].jam, false)) ob_held.erase(ob_held.begin() + i); else i++; } }\nvoid dequeue_external_messages(RDRAM_ARG1) {\n    ob_retry_held(PASS_RDRAM1);\n'),
 ('        ob_ext_pending++; external_messages.enqueue(cur_mesg);','        ob_held.push_back(cur_mesg);'),
 ('{ ob_ext_pending++; external_messages.enqueue(to_send); }','ob_held.push_back(to_send);'),
 ('    external_messages.wait_dequeue(to_send); ob_ext_pending--;','    ob_retry_held(PASS_RDRAM1); external_messages.wait_dequeue(to_send); ob_ext_pending--;')],'ob_held')
# 받을 줄이 없는 소식(mq = 0)은 원래 기계처럼 버린다
sub('ultramodern/src/mesgqueue.cpp',[
 ('    QueuedMessage to_send;\n    std::vector<QueuedMessage> requeued_messages{};','    QueuedMessage to_send; // ob_nullmq\n    std::vector<QueuedMessage> requeued_messages{};'),
 ('        drained++;\n','        drained++; if (!to_send.mq) continue;\n'),
 ('external_messages.wait_dequeue(to_send); ob_ext_pending--;\n    ultramodern::exit_thread_if_stopping();\n','external_messages.wait_dequeue(to_send); ob_ext_pending--;\n    ultramodern::exit_thread_if_stopping();\n    if (!to_send.mq) return;\n'),
 ('        ultramodern::exit_thread_if_stopping();\n        if (!do_send','        ultramodern::exit_thread_if_stopping();\n        if (!to_send.mq) return;\n        if (!do_send')],'ob_nullmq')
# 시계: 기다리는 동안 게임이 같은 시계를 다시 맞추거나 지워도 순서가 깨지지 않게, 맞춘 순간의 값을 따로 들고 있는다
sub('ultramodern/src/timer.cpp',[
 ('struct AddTimerAction {\n    PTR(OSTimer) timer;\n};','struct AddTimerAction { // ob_timer_copy\n    PTR(OSTimer) timer; OSTime timestamp, interval; PTR(OSMesgQueue) mq; OSMesg msg;\n};'),
 ('    timer_context.action_queue.enqueue(AddTimerAction{ t_ });','    timer_context.action_queue.enqueue(AddTimerAction{ t_, t->timestamp, t->interval, mq, msg });')],'ob_timer_copy')
p=os.path.join(rt,'ultramodern/src/timer.cpp'); s=open(p).read()
if 'ob_timers' not in s:
    a=s.index('    // Lambda comparator function to keep the set ordered'); b=s.index('void ultramodern::init_timers(')
    s=s[:a]+'''    std::vector<AddTimerAction> ob_timers;
    auto act = [&](const Action& action) {
        ultramodern::exit_thread_if_stopping(); const PTR(OSTimer) who = std::holds_alternative<AddTimerAction>(action) ? std::get<AddTimerAction>(action).timer : std::get<RemoveTimerAction>(action).timer;
        std::erase_if(ob_timers, [&](const AddTimerAction& x) { return x.timer == who; });
        if (const auto* add = std::get_if<AddTimerAction>(&action)) ob_timers.push_back(*add);
    };
    for (Action cur;;) {
        while (timer_context.action_queue.try_dequeue(cur)) act(cur);
        while (ob_timers.empty()) { timer_context.action_queue.wait_dequeue(cur); act(cur); }
        auto it = std::min_element(ob_timers.begin(), ob_timers.end(), [](const AddTimerAction& a, const AddTimerAction& b) { return a.timestamp < b.timestamp; });
        const auto left = ticks_to_timepoint(it->timestamp) - std::chrono::high_resolution_clock::now();
        if (left.count() > 0 && timer_context.action_queue.wait_dequeue_timed(cur, left)) { act(cur); continue; }
        if (ticks_to_timepoint(it->timestamp) > std::chrono::high_resolution_clock::now()) continue;
        ultramodern::enqueue_external_message_src(it->mq, it->msg, false, ultramodern::EventMessageSource::Timer);
        if (it->interval != 0) it->timestamp = it->interval + time_now(); else ob_timers.erase(it);
    }
}

'''+s[b:]
    s=s.replace('#include <thread>\n','#include <algorithm>\n#include <thread>\n#include <vector>\n',1); open(p,'w').write(s)
# 소리 장치의 남은 길이는 원래 재생 중인 한 묶음의 나머지다. 그보다 크게 알려 주면 다음 묶음 길이를 음수로 계산하는 게임이 있다
sub('ultramodern/src/audio.cpp',[
 ('static uint32_t sample_rate = 48000;\n','static uint32_t sample_rate = 48000;\n#include <atomic>\nstatic std::atomic<uint32_t> ob_ai_last{0};\n'),
 ('    // Calculate the number of samples from the number of bytes.\n','    ob_ai_last = byte_count;\n    // Calculate the number of samples from the number of bytes.\n'),
 ('    return buffered_byte_count;\n','    const uint32_t last = ob_ai_last; return buffered_byte_count < last ? buffered_byte_count : last;\n')],'ob_ai_last')
# 세이브를 조금씩 자주 쓰는 게임: 0.5초 동안 더 쓰지 않거나 4초가 지나면 한 번만 파일로 남긴다. 내용이 그대로면 남기지 않는다
sub('librecomp/src/pi.cpp',[
 ('''        constexpr int64_t wait_time_microseconds = 10000;
        constexpr int max_actions = 128;
        int num_actions = 0;
''','''        int64_t ob_save_quiet = 10000; auto ob_first = std::chrono::steady_clock::now();
'''),
 ('''        while (save_context.write_sempahore.wait(wait_time_microseconds) && num_actions < max_actions) {
            save_buffer_updated = true;
            num_actions++;
        }
''','''        while (save_context.write_sempahore.wait(ob_save_quiet)) {
            if (!save_buffer_updated) { ob_first = std::chrono::steady_clock::now(); ob_save_quiet = 500000; }
            save_buffer_updated = true;
            if (std::chrono::steady_clock::now() - ob_first > std::chrono::seconds(4)) break;
        }
        if (save_buffer_updated) {
            static std::vector<char> ob_last; std::vector<char> now;
            { std::lock_guard lock { save_context.save_buffer_mutex }; now = save_context.save_buffer; }
            if (now == ob_last) save_buffer_updated = false; else ob_last = std::move(now);
        }
''')],'ob_save_quiet')
# 그리기 장치 멈춤(FREEZE). 화면을 바꾼 게임이 장치를 멈추면, 다음 그림이 끝났다는 소식은 멈춤이 풀리고 실제로 그릴 만한 시간(ob_game_rdp_vis 번의 화면 신호)이 지나야 간다
sub('ultramodern/src/events.cpp',[
 ('void dp_complete() {\n    uint8_t* rdram = events_context.rdram;\n    std::lock_guard lock{ events_context.message_mutex };\n','''// ob_game_rdp_vis: -1이면 멈춤을 보지 않는다
int ob_game_rdp_vis(uint8_t* rdram);
static bool ob_dp_frozen = false; static int ob_dp_pending = 0, ob_dp_since = 1000;
static bool ob_dp_hold() { const int k = ob_game_rdp_vis(events_context.rdram); return k >= 0 && (ob_dp_frozen || ob_dp_since < k); }
static void ob_dp_send() { uint8_t* rdram = events_context.rdram; if (--ob_dp_pending > 0) ob_dp_since = 0; ultramodern::enqueue_external_message_src(events_context.dp.mq, events_context.dp.msg, false, ultramodern::EventMessageSource::Dp); }
void ob_dp_freeze(bool on) { std::lock_guard lock{ events_context.message_mutex }; if (ob_dp_frozen && !on) ob_dp_since = 0; ob_dp_frozen = on; if (ob_dp_pending && !ob_dp_hold()) ob_dp_send(); }
static void ob_dp_retrace() { if (!ob_dp_frozen && ob_dp_since < 1000) ob_dp_since++; if (ob_dp_pending && !ob_dp_hold()) ob_dp_send(); }     // message_mutex를 잡은 채로 부른다
void dp_complete() {
    uint8_t* rdram = events_context.rdram;
    std::lock_guard lock{ events_context.message_mutex };
    if (ob_dp_pending || ob_dp_hold()) { ob_dp_pending++; return; }
'''),
 ('                remaining_retraces = cur_state->retrace_count;\n            }\n','                remaining_retraces = cur_state->retrace_count;\n            }\n            ob_dp_retrace();\n'),
 ('void vi_thread_func() {\n','static void ob_dp_retrace();\nvoid vi_thread_func() {\n')])
sub('librecomp/src/dp.cpp',[
 ('extern "C" void osDpSetStatus_recomp(','void ob_dp_freeze(bool on); // ob_game_\nextern "C" void osDpSetStatus_recomp('),
 ('    update_bit(rdp_state, ctx->r4, RDPStatusBit::Flush);\n','    update_bit(rdp_state, ctx->r4, RDPStatusBit::Flush);\n    if (ctx->r4 & 0xC) ob_dp_freeze((rdp_state & 2) != 0);\n')])
# 0xA0000000부터 8MB는 캐시를 거치지 않는 보통 메모리다 (장치 자리가 아니다)
p=os.path.join(rt,'N64Recomp/include/recomp.h'); s=open(p,encoding='utf-8',errors='surrogateescape').read()
a='    if ((a & 0xE0000000u) == 0xA0000000u) {\n'; assert a in s
if '0xA0000000u < 0x800000u' not in s: open(p,'w',encoding='utf-8',errors='surrogateescape').write(s.replace(a,'    if (a - 0xA0000000u < 0x800000u) return a & 0x7FFFFFu;\n'+a))
print('fixup_game 됨')
