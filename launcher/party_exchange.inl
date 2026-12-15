namespace dcp::online {
namespace pg {
// Hello is the only format-10 packet left: it advertises format-11
// trade support (p[2] bit0). Single-gift codes were removed in trade5.
enum Code : uint8_t { Hello=1 };
inline void put(Body& b,int off,uint64_t v){for(int i=0;i<8;i++)b[off+i]=uint8_t(v>>(8*i));}
inline uint64_t get(const Body& b,int off){uint64_t v=0;for(int i=7;i>=0;i--)v=(v<<8)|b[off+i];return v;}
#include "party_trade_session.inl"
struct Link {
    uint64_t room=0,me=0,other=0,nonce=0,remote=0,last=0,seen=0;
    std::weak_ptr<net::PeerSocket> socket;
    bool failed=false;
    bool peer_cap11=false;
    bool peer_old=false; // peer hello without format-11 support
    TradeSession tr;
    void clear(){
        if(auto s=socket.lock()){std::vector<Body> discard;s->gift_io(0,nullptr,discard);}
        *this=Link{};
    }
    void begin(std::shared_ptr<net::PeerSocket> s,uint64_t r,uint64_t a,uint64_t b){
        clear();socket=s;room=r;me=a;other=b;nonce=net::random_u64();
        if(exists(base11()+"ticket")){
            Ticket11 tt{};
            if(!load11(tt)||tt.self!=me||tt.peer!=other||tt.room!=room){failed=true;return;}
            tr.ticket=tt;tr.stored=true;tr.capable=true;peer_cap11=true;
            tr.round=tt.round;
            tr.mine=proposal_of(tt.out_items,tt.my_count,tt.my_gold);
            tr.peer=proposal_of(tt.in_items,tt.peer_count,tt.peer_gold);
            for(int i=0;i<tt.my_count;i++)tr.my_pos[i]=tt.out_pos[i];
            tr.peer_header=tr.peer_complete=true;tr.peer_hash=tt.peer_hash;
            tr.my_signed=tt.flags&1;tr.peer_signed=tt.flags&2;
            tr.applied=marked11(tt,"applied");
            tr.peer_recorded=marked11(tt,"peer_recorded");
            tr.peer_applied=marked11(tt,"peer_applied");
            tr.ack=marked11(tt,"ack");
            // Markers are written in order; a crash between them must
            // not lose the stronger fact (ack implies peer applied
            // implies peer recorded). Completion stays idempotent.
            if(tr.ack)tr.peer_applied=true;
            if(tr.peer_applied)tr.peer_recorded=true;
            tr.confirm.my_confirm=tr.confirm.peer_confirm=true;
            tr.confirm.have_peer=true;
            tr.confirm.my_hash=tt.my_hash;tr.confirm.peer_hash=tt.peer_hash;
            tr.phase=tr.applied?TradeSession::Applied:TradeSession::Recorded;
        }
        // Trade screen opened: prune old done/aborted records. The
        // active ticket (just loaded above) is protected inside.
        prune11();
    }
    Body packet()const{
        Body p{};p[0]=9;p[3]=10;p[1]=Hello;p[2]=1; // p[2] bit0: format 11 trade
        put(p,4,room);put(p,12,nonce);put(p,20,remote);
        return p;
    }
    void receive(const Body& b,uint64_t now){
        if(b[0]!=9||get(b,4)!=room || !get(b,12))return;
        if(b[3]==11){
            if(!remote)remote=get(b,12);
            if(remote!=get(b,12)){
                if(now-seen<3000)return;
                remote=get(b,12);seen=0;
                tr.peer_session_reset(); // new peer session: ctr restarted
            }
            if(get(b,20)!=nonce)return;
            seen=now;peer_cap11=true;peer_old=false;tr.capable=true;
            tr.receive(b,room,me,other,nonce,remote,now);
            return;
        }
        if(b[3]!=10)return;
        if(!remote)remote=get(b,12);
        if(remote!=get(b,12)){
            if(now-seen<3000)return;
            remote=get(b,12);seen=0;
            tr.peer_session_reset(); // new peer session: ctr restarted
        }
        if(get(b,20)!=nonce)return;
        seen=now;
        if(b[1]==Hello&&(b[2]&1)){peer_cap11=true;peer_old=false;tr.capable=true;}
        else if(!peer_cap11)peer_old=true; // old build: no trade support
    }
    // ---- format 11 trade ----
    bool make_ticket(Ticket11& t,std::string* why=nullptr){
        auto fail=[&](const char* m){if(why)*why=m;return false;};
        auto bytes=readfile(file());
        if(bytes.size()!=kSaveFileSize)return fail("M01 세이브 파일 읽기 실패");
        auto inv=DecodeSavedBags(bytes);
        if(!inv.loaded||inv.active<0||inv.active>2)return fail("M02 현재 DATA 확인 실패");
        t=Ticket11{};
        t.self=me;t.peer=other;t.room=room;
        t.id=tr.trade_id(room,me,other,nonce,remote);
        t.round=tr.round;t.slot=uint8_t(inv.active);
        t.my_count=tr.mine.count;t.peer_count=tr.peer.count;
        t.my_gold=tr.mine.gold;t.peer_gold=tr.peer.gold;
        t.gold_before=slot_gold(bytes,t.slot);
        if(!gold_ok(t.gold_before,t.my_gold,t.peer_gold))return fail("M03 골드 잔액·상한 오류");
        t.gold_after=t.gold_before-t.my_gold+t.peer_gold;
        for(int i=0;i<tr.mine.count;i++){t.out_pos[i]=tr.my_pos[i];t.out_items[i]=tr.mine.items[i];}
        for(int i=0;i<tr.peer.count;i++)t.in_items[i]=tr.peer.items[i];
        t.flags=(tr.my_signed?1:0)|(tr.peer_signed?2:0);
        t.my_hash=proposal_hash(tr.mine);t.peer_hash=proposal_hash(tr.peer);
        t.combined=combined_hash(room,me,t.my_hash,other,t.peer_hash,t.id);
        if(!choose_dest(inv,t))return fail("M04 창고 빈칸 부족");
        return validate11(t,bytes,true,why);
    }
    void trade_action(const Json& q,uint64_t now){
        auto act=q["action"].as_string();
        if(act=="trade_typing"){tr.my_typing=q["on"].as_bool()?1:0;return;}
        if(!tr.capable)return;
        if(act=="trade_set"){
            if(tr.stored||tr.phase==TradeSession::Recorded||tr.phase==TradeSession::Applied)return;
            if(tr.phase==TradeSession::Done)tr.reset_round(false);
            if(tr.phase==TradeSession::Failed)tr.reset_round(true);
            auto bytes=readfile(file());
            auto inv=DecodeSavedBags(bytes);
            if(!inv.loaded||q["revision"].as_int()!=inv.revision){
                tr.error="저장 정보가 바뀌었어요. 메뉴를 다시 열어 주세요.";return;
            }
            Proposal p;p.gold=uint32_t(q["gold"].as_int(0));
            Position pos[kMaxItems]{};
            auto cells=q["cells"].items();
            if(cells.size()>kMaxItems||p.gold>kGoldCap){tr.error="제안이 올바르지 않아요.";return;}
            bool abnormal=false;
            for(size_t i=0;i<cells.size();i++){
                pos[i]={int(cells[i]["data"].as_int(-1)),int(cells[i]["character"].as_int(-1)),
                        int(cells[i]["bag"].as_int(-1)),int(cells[i]["cell"].as_int(-1))};
                const auto* bag=lookup(inv,pos[i]);
                if(!bag){tr.error="선택한 칸을 찾을 수 없어요.";return;}
                for(size_t j=0;j<i;j++)if(pos[j]==pos[i]){tr.error="같은 칸을 두 번 골랐어요.";return;}
                if(!offer_mode_trade(*bag,pos[i].cell,true)){
                    tr.error="거래할 수 없는 장비가 포함됐어요.";return;
                }
                p.items[p.count]={normalized(bag->rows[pos[i].cell].record),uint8_t(bag->klass)};
                if(abnormal_item(p.items[p.count].record))abnormal=true;
                p.count++;
            }
            if(p.gold>slot_gold(bytes,inv.active)){tr.error="골드가 부족해요.";return;}
            std::vector<uint8_t> sig;
            if(abnormal){
                auto key=dev_key_bytes();
                if(key.empty()){tr.error="비정상 아이템이라 개발자 서명이 필요해요. 개발자 키가 있어야 보낼 수 있어요.";return;}
                uint64_t id=tr.trade_id(room,me,other,nonce,remote);
                auto msg=signature_message(room,me,other,id,proposal_hash(p));
                sig=trade_sig::sign(msg,key.data(),key.size());
                if(sig.empty()){tr.error="개발자 서명에 실패했어요.";return;}
                // PS4NX: a key file that is not this build's key signs fine but every peer refuses it; say so here.
                if(!trade_sig::verify(msg,sig.data(),sig.size())){
                    tr.error="개발자 키 파일(dev_trade_key.pem)이 이 버전의 서명 키와 맞지 않아요.";return;
                }
            }
            bool unchanged = tr.phase==TradeSession::Proposing && p==tr.mine;
            if(!proposal_change_allowed(tr.confirm.my_confirm,unchanged)){
                tr.error="확인 후에는 목록을 바꿀 수 없어요. 확인을 먼저 취소하세요.";
                return;
            }
            tr.mine=p;
            for(int i=0;i<kMaxItems;i++)tr.my_pos[i]=pos[i];
            tr.my_revision=inv.revision;
            tr.my_signed=abnormal;tr.my_sig=sig;
            if(!unchanged){
                tr.seq++;
                tr.confirm.my_proposal_changed(tr.seq,proposal_hash(p));
            }else{
                tr.confirm.note_my_proposal(tr.seq,proposal_hash(p));
            }
            tr.phase=TradeSession::Proposing;tr.phase_since=now;tr.error.clear();
        }else if(act=="trade_propose"){
            // 제안 button: lock my current list. Any later list change on
            // either side cancels both locks (ConfirmState handles it).
            if(tr.stored)return;
            if(tr.phase==TradeSession::Idle){
                // Proposing an untouched (empty) list is valid: 0 items.
                tr.phase=TradeSession::Proposing;tr.phase_since=now;
            }
            if(tr.phase!=TradeSession::Proposing)return;
            tr.confirm.note_my_proposal(tr.seq,proposal_hash(tr.mine));
            if(!q["on"].as_bool()){
                tr.confirm.set_my_locked(false);tr.error.clear();return;
            }
            // Locking my own list does not wait for the peer proposal to
            // finish assembling; 확인 still requires completeness. This
            // keeps both sides' 제안 state convergent regardless of
            // packet order.
            if(tr.peer_complete){
                if(tr.mine.empty()&&tr.peer.empty()){tr.error="양쪽 다 비어 있어 거래할 수 없어요.";return;}
                Ticket11 t;std::string why;
                if(!make_ticket(t,&why)){
                    tr.error="제안 불가 · "+why;return;
                }
            }
            tr.confirm.set_my_locked(true);tr.error.clear();
        }else if(act=="trade_confirm"){
            if(tr.phase!=TradeSession::Proposing||tr.stored)return;
            tr.confirm.note_my_proposal(tr.seq,proposal_hash(tr.mine));
            if(!q["on"].as_bool()){tr.confirm.my_confirm=false;return;}
            if(!tr.confirm.both_locked()){
                tr.error="양쪽 다 제안 버튼을 눌러야 확인할 수 있어요.";return;
            }
            if(!tr.peer_complete){tr.error="상대 제안을 아직 다 받지 못했어요.";return;}
            if(tr.mine.empty()&&tr.peer.empty()){tr.error="양쪽 다 비어 있어 거래할 수 없어요.";return;}
            Ticket11 t;std::string why;
            if(!make_ticket(t,&why)){
                tr.error="확인 불가 · "+why;return;
            }
            tr.confirm.set_my_confirm(true);tr.error.clear();
        }else if(act=="trade_cancel"){
            if(tr.stored)return;
            tr.confirm.set_my_locked(false);
            if(auto s=socket.lock()){
                Body out=tr.packet(room,nonce,remote,
                                   tr.trade_id(room,me,other,nonce,remote),24);
                std::vector<Body> inbox;s->gift_io(other,&out,inbox);
                for(auto& p:inbox)receive(p,now);
            }
        }
    }
    uint64_t trade_disk_poll=0,trade_disk_wait=0;
    void trade_apply_live(uint64_t now_ms){
        if(!tr.stored||tr.applied||!tr.peer_recorded||tr.peer_aborted)return;
        auto state=gift_save_state();
        if(state==GS_WAIT||state==GS_START||state==GS_RUN)return;
        if(trade_disk_poll&&now_ms-trade_disk_poll<250)return;
        trade_disk_poll=now_ms;
        if(tr.reserved.empty())
            tr.reserved=readfile(base11()+"reserved_"+std::to_string(tr.ticket.id)+".dat");
        const Bytes& old=tr.reserved;
        auto now=readfile(file());
        if(marked11(tr.ticket,"live11")&&confirmed11(tr.ticket,old,now)){
            if(!mark11(tr.ticket,"applied")){
                tr.phase=TradeSession::Failed;
                tr.error="S01 완료 표시 기록 실패 · SD 확인 · 기록 보존";return;}
            tr.applied=true;tr.phase=TradeSession::Applied;tr.phase_since=now_ms;last=0;return;
        }
        if(gift_transfer_id()==tr.ticket.id&&state==GS_DONE){
            if(!trade_disk_wait)trade_disk_wait=now_ms;
            if(now_ms-trade_disk_wait<4000)return;
        }
        if(old.size()!=kSaveFileSize){
            tr.phase=TradeSession::Failed;
            tr.error="S02 예약본 읽기 실패 · party11 기록 보존";return;
        }
        if(gift_transfer_id()==tr.ticket.id){
            // Saver finished without a confirmed result (changed/io/
            // timeout...). Surface the exact saver state; retry a few
            // times only while the save file is untouched.
            const char* why=state==GS_LOCATION?"S03 저장 위치 오류 · 마굿간/성문 확인":
                state==GS_BUSY?"S04 저장 사용 중":
                state==GS_ENGINE?"S05 게임 저장 기능 오류":
                state==GS_IO?"S06 저장 입출력 오류":
                state==GS_CHANGED?"S07 저장 중 상태 변경":
                state==GS_TIMEOUT?"S08 저장 응답 없음":
                "S09 저장 결과 불일치 · 골드/장비 반영 확인";
            if(now!=old||++tr.apply_tries>8){
                tr.phase=TradeSession::Failed;tr.abort_final=false;
                tr.error=std::string(why)+" · 기록 보존 · B로 닫고 상태 확인";return;
            }
            tr.error=std::string(why)+" · 재시도 중";
            trade_disk_wait=0;
        }else if(now!=old){
            tr.phase=TradeSession::Failed;
            tr.error="S10 반영 전 세이브 변경 · 기록 보존 · B로 닫고 상태 확인";return;
        }
        std::string why;
        auto out=compose11(tr.ticket,old,&why);
        if(out.empty()){
            tr.phase=TradeSession::Failed;
            tr.error="반영 준비 실패 · "+why+" · 기록 보존";return;
        }
        if(!publish(base11()+"backup_"+std::to_string(tr.ticket.id)+".dat",old)){
            tr.phase=TradeSession::Failed;
            tr.error="S11 백업 기록 실패 · SD 여유 공간 확인";return;
        }
        if(!mark11(tr.ticket,"live11")){
            tr.phase=TradeSession::Failed;
            tr.error="S12 반영 표시 기록 실패 · SD 확인";return;
        }
        gift_edit edits[6];int n=0;
        for(int i=0;i<tr.ticket.my_count;i++){
            auto off=at(tr.ticket.out_pos[i]);
            edits[n].data=tr.ticket.out_pos[i].data;
            edits[n].off=unsigned(off-edits[n].data*kDataSlotStride);
            std::memcpy(edits[n].before,old.data()+off,84);
            std::memcpy(edits[n].after,out.data()+off,84);n++;
        }
        for(int i=0;i<tr.ticket.peer_count;i++){
            auto off=at(tr.ticket.dest_pos[i]);
            edits[n].data=tr.ticket.dest_pos[i].data;
            edits[n].off=unsigned(off-edits[n].data*kDataSlotStride);
            std::memcpy(edits[n].before,old.data()+off,84);
            std::memcpy(edits[n].after,out.data()+off,84);n++;
        }
        if(!gift_trade_queue(tr.ticket.id,old[0x20eb14],edits,n,
                             tr.ticket.gold_before,tr.ticket.gold_after,
                             gift_inventory_hash(old.data(),old[0x20eb14]))){
            if(++tr.apply_tries>8){
                tr.phase=TradeSession::Failed;
                tr.error="S13 저장 큐 등록 실패 · 기록 보존 · B로 닫고 다시 열기";
            }else tr.error="S13 저장 큐 대기 중 · 재시도 중";
        }else{
            tr.apply_started=true;tr.error.clear();
        }
    }
    void trade_tick(uint64_t now){
        if(!tr.capable)return;
        tr.confirm.apply_pending();
        if((tr.phase==TradeSession::Proposing||
            (tr.phase==TradeSession::Failed&&!tr.abort_final))&&
           tr.confirm.both_confirmed()&&!tr.stored){
            if(!tr.record_since)tr.record_since=now;
            if(!tr.last_record_try||now-tr.last_record_try>=1000){
                tr.last_record_try=now;
                Ticket11 t;std::string why;
                auto bytes=readfile(file());
                uint32_t revision=bytes.size()==kSaveFileSize?dcgift::load32(bytes.data()):0;
                if(make_ticket(t,&why)&&record11(t,revision,&why)){
                    tr.ticket=t;tr.stored=true;tr.phase=TradeSession::Recorded;
                    tr.phase_since=now;tr.error.clear();tr.record_since=0;
                }else if(record_retry_expired(tr.record_since,now)){
                    // Final failure: only now tell the peer to abort.
                    // Nothing was applied on this side.
                    tr.phase=TradeSession::Failed;tr.abort_final=true;
                    tr.phase_since=now;
                    tr.error="기록 실패 · "+why+" · 아이템 이동 없음 · B로 닫기";
                    printf("Trade11 record failed: %s\n",why.c_str());
                }else{
                    tr.phase=TradeSession::Failed; // retrying, not aborted
                    tr.error="기록 재시도 중 · "+why;
                }
            }
        }
        if(tr.phase==TradeSession::Recorded&&!tr.peer_recorded&&
           now-tr.phase_since>15000&&!tr.peer_aborted)
            tr.error=now-tr.phase_since>60000?
                "W01 상대 기록 대기 중 · 상대 화면에서 제안·확인 체크가 풀려 있으면 다시 눌러 달라고 하세요. B로 닫았다 다시 열어도 기록은 이어져요.":
                "W01 상대 기록 대기 중 · 상대 화면을 확인하세요";
        if(tr.phase==TradeSession::Applied&&!tr.peer_applied&&
           now-tr.phase_since>15000)
            tr.error=now-tr.phase_since>30000?
                "W02 상대 저장 완료 대기 중 · 양쪽 다 거래 화면을 열어 두세요. B로 닫았다 다시 열어도 기록은 보존되고 이어져요.":
                "W02 상대 저장 완료 대기 중 · 상대 화면을 확인하세요";
        if(tr.phase==TradeSession::Applied&&tr.peer_applied&&!tr.ack&&
           now-tr.phase_since>15000)
            tr.error=now-tr.phase_since>30000?
                "W03 상대 최종 확인 대기 중 · 양쪽 다 거래 화면을 열어 두세요. B로 닫았다 다시 열어도 기록은 보존되고 이어져요.":
                "W03 상대 최종 확인 대기 중";
        if(tr.stored&&tr.peer_recorded&&!marked11(tr.ticket,"peer_recorded"))
            mark11(tr.ticket,"peer_recorded");
        if(tr.stored&&tr.peer_applied&&!marked11(tr.ticket,"peer_applied"))
            mark11(tr.ticket,"peer_applied");
        if(tr.stored&&tr.ack&&!marked11(tr.ticket,"ack"))
            mark11(tr.ticket,"ack");
        trade_apply_live(now);
        if(tr.stored&&tr.applied&&tr.peer_applied&&tr.ack){
            // Both saves are final: retire the ticket idempotently
            // (never re-apply), advance the round, and keep acking
            // with the ORIGINAL id/combined until the peer proves it
            // also completed. Resetting first and recomputing the
            // hash from empty proposals was the trade6 asymmetric
            // "거래 완료 vs 상대 확인 중" bug.
            auto dir=base11();dir.pop_back();
            std::string hist=history11(tr.ticket.id);
            if(!exists(hist))rename(dir.c_str(),hist.c_str());
            else if(exists(base11()+"ticket")&&!exists(hist+"_dup"))
                rename(dir.c_str(),(hist+"_dup").c_str());
            uint64_t done_id=tr.ticket.id;
            Hash done_comb=tr.ticket.combined;
            uint32_t done_round=tr.ticket.round;
            tr.reset_round(true);
            tr.trail.finish(done_id,done_comb,done_round);
            // Just-retired record is protected (trailing ack may
            // still need its ticket); older records are pruned now
            // instead of accumulating one folder per trade.
            prune11(done_id);
            tr.phase=TradeSession::Done;tr.phase_since=now;
            tr.error="거래 완료";
        }
        if(tr.phase==TradeSession::Done&&now-tr.phase_since>20000){
            // Screen may go idle, but the trailing ack keeps being
            // interleaved until the peer's ack arrives.
            tr.phase=TradeSession::Idle;tr.error.clear();
        }
    }
    uint64_t last_now=0;
    Json trade_view(){
        Json v;
        v.set("capable",tr.capable);
        const char* phase=tr.phase==TradeSession::Proposing?"proposing":
            tr.phase==TradeSession::Recorded?"recorded":
            tr.phase==TradeSession::Applied?"applied":
            tr.phase==TradeSession::Done?"done":
            tr.phase==TradeSession::Failed?"failed":"idle";
        v.set("phase",std::string(phase));
        v.set("round",int(tr.round));
        v.set("my_gold",int(tr.mine.gold));v.set("peer_gold",int(tr.peer.gold));
        v.set("my_locked",tr.confirm.my_locked);
        v.set("peer_locked",tr.confirm.peer_locked);
        v.set("both_locked",tr.confirm.both_locked());
        v.set("my_confirm",tr.confirm.my_confirm);
        v.set("peer_confirm",tr.confirm.peer_confirm);
        v.set("peer_complete",tr.peer_complete);
        v.set("peer_issue",tr.peer_issue);
        v.set("peer_typing",peer_typing_active(tr.peer_typing_until,last_now));
        v.set("stored",tr.stored);v.set("applied",tr.applied);
        v.set("peer_recorded",tr.peer_recorded);
        v.set("peer_applied",tr.peer_applied);v.set("ack",tr.ack);
        v.set("ack_pending",tr.trail.pending());
        v.set("my_signed",tr.my_signed);v.set("peer_signed",tr.peer_signed);
        v.set("dev_key",exists(std::string(nx_platform_root())+"/dev_trade_key.pem")||exists(std::string(nx_platform_root())+"/dev_trade_key.der"));
        v.set("error",tr.error);
        Json mine=Json::Array(),theirs=Json::Array();
        for(int i=0;i<tr.mine.count;i++)mine.push(trade_item_json(tr.mine.items[i]));
        if(tr.peer_complete)
            for(int i=0;i<tr.peer.count;i++)theirs.push(trade_item_json(tr.peer.items[i]));
        v.set("my_items",mine);v.set("peer_items",theirs);
        v.set("peer_count",int(tr.peer.count));
        return v;
    }
    Json view(const std::string& name,uint64_t now){
        Json v;std::string state="ready";
        last_now=now;
        if(failed)state="failed";
        else if(peer_typing_active(tr.peer_typing_until,now))state="typing";
        else if(peer_old&&!peer_cap11&&seen&&now-seen<3500)state="version";
        else if(seen && now-seen<3500){
            Json entry;entry.set("account",std::to_string(other));entry.set("name",name);
            Json arr=Json::Array();arr.push(entry);v.set("peers",arr);
        }
        v.set("state",state);v.set("name",name);
        v.set("trade",trade_view());
        return v;
    }
    Json step(std::shared_ptr<net::PeerSocket> s,uint64_t r,uint64_t a,uint64_t b,const std::string& name,const Json& q,uint64_t now){
        auto act=q["action"].as_string();
        Json off;off.set("state","disabled");
        if(!s||!r||!a||!b||a==b||act=="close"){clear();return off;}
        if(room!=r||me!=a||other!=b||socket.lock()!=s)begin(s,r,a,b);
        if(!nonce||failed){failed=true;return view(name,now);}
        std::vector<Body> inbox;
        if(!s->gift_io(other,nullptr,inbox)){
            // Peer vanished from the lobby/P2P link: while they are
            // known to be in the gold keyboard (or just dropped),
            // keep the session and show the typing state instead of
            // clearing everything and warning about member count.
            if(peer_typing_active(tr.peer_typing_until,now)||
               (seen&&now-seen<kMemberGraceMs)){
                if(act.rfind("trade_",0)==0)trade_action(q,now);
                return view(name,now);
            }
            clear();return off;
        }
        for(auto& p:inbox)receive(p,now);
        if(act.rfind("trade_",0)==0)trade_action(q,now);
        trade_tick(now);
        if(!last||now-last>=450||!act.empty()){
            Body out=packet();last=now;
            if(!s->gift_io(other,&out,inbox)){clear();return off;}
            for(auto& p:inbox)receive(p,now);
        }
        if(tr.capable&&remote&&(now-tr.last_send>=120||act.rfind("trade_",0)==0||tr.my_typing>=0)){
            Body out=tr.next_packet(room,me,other,nonce,remote);
            tr.last_send=now;
            if(!s->gift_io(other,&out,inbox)){clear();return off;}
            for(auto& p:inbox)receive(p,now);
            trade_tick(now);
        }
        return view(name,now);
    }
};
}
net::Json party_step(std::shared_ptr<net::PeerSocket> s,uint64_t r,uint64_t me,uint64_t other,const std::string& name,const net::Json& q){
    static pg::Link link;
    const auto now=std::chrono::steady_clock::now().time_since_epoch();
    return link.step(s,r,me,other,name,q,std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}
}
