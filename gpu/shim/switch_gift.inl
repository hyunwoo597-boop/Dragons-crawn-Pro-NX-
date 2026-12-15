// Party trade UX (format 11 only; single gift removed in trade5).
namespace {
using GiftJson=dcp::net::Json;
struct PartyMenu {
    bool open=false, picking=false, done_seen=false;
    int bag=0,cursor=0;
    int focus=0; // trade rows: 0-2 mine, 3 my gold, 4-6 peer, 7 peer gold, 8 제안, 9 확인
    dcp::trade::Selection sel;
    static uint64_t cell_key(const dcp::gift::Position& p){
        return uint64_t(p.data)*100000+uint64_t(p.character)*1000+
               uint64_t(p.bag)*10+uint64_t(p.cell);
    }
    static dcp::gift::Position key_cell(uint64_t k){
        return {int(k/100000),int(k/1000)%100,int(k/10)%100,int(k%10)};
    }
    uint32_t gold_offer=0;
    bool trade_capable()const{return view["trade"]["capable"].as_bool();}
    std::string trade_phase()const{return view["trade"]["phase"].as_string();}
    bool selected(const dcp::gift::Position& pos)const{
        return sel.contains(cell_key(pos));
    }
    void send_trade_set(){
        GiftJson q;q.set("action","trade_set");
        q.set("gold",int(gold_offer));q.set("revision",inventory.revision);
        GiftJson cells=GiftJson::Array();
        for(int i=0;i<sel.count;i++){
            auto pos=key_cell(sel.keys[i]);
            GiftJson c;c.set("data",pos.data);c.set("character",pos.character);
            c.set("bag",pos.bag);c.set("cell",pos.cell);cells.push(c);
        }
        q.set("cells",cells);
        view=dcp::online::gift_sync(std::move(q));
        auto err=view["trade"]["error"].as_string();
        status=err;status_red=!err.empty();
    }
    int phase=0;
    double started=0;
    double ineligible_since=0; // members flap grace (gold keyboard)
    uint64_t party=0,partner=0;
    bool resume=false;
    uint64_t peer=0;
    dcp::gift::Inventory inventory;
    GiftJson view;
    std::string status;
    bool status_red=false; // block/error status renders red
    std::string state()const{return view["state"].as_string();}
    void action(const char* name){
        GiftJson q; q.set("action",name);
        view=dcp::online::gift_sync(std::move(q));
        picking=false;
    }
};
PartyMenu gift;
std::string GiftName(const dcgift::Row& row){
    using dcgift::Kind;
    switch(row.kind){
    case Kind::Empty:return "빈칸";
    case Kind::Skill:return "스킬";
    case Kind::Unknown:return row.name.empty()?"판독 불가":dcgift::DisplayName(row);
    default:return dcgift::DisplayName(row);
    }
}
std::string GiftDetails(const dcgift::Row& row){
    return "내구도 "+std::to_string(row.current/100)+" / "+std::to_string(row.maximum/100)+
           "    공격 최소 또는 방어 "+std::to_string(row.record[80]);
}

std::string GiftFriendLabel(const GiftJson& p){
    auto id=p["account"].as_string();
    return p["name"].as_string()+"  #"+id.substr(id.size()>6?id.size()-6:0);
}
}
void ResetGift(){
    if(gift.open){gift_save_cancel();gift.action("close");}
    gift=PartyMenu{};
}
void OpenGift(){
    ResetGift();gift.open=true;
    gift.inventory.error="비밀번호 방 확인 중";
}
bool prepare_gift(bool back){
    GiftJson q;q.set("action","probe");
    auto p=dcp::online::gift_sync(q);
    auto room=p["room"].as_u64(),peer=p["peer"].as_u64();
    if(gift.phase==0){
        if(back){ResetGift();return false;}
        if(p["state"].as_string()!="eligible"){
            gift.view=p;gift.inventory.error.clear();return false;
        }
        gift.party=room;gift.partner=peer;
        gift.inventory=dcp::gift::BeginGift();
        if(!gift.inventory.loaded){gift.phase=-1;return false;}
        gift.resume=dcp::gift::resuming();
        if(gift.resume){gift.phase=3;return true;}
        gift.inventory.loaded=false;
        if(!gift_save_queue()){gift.phase=-1;gift.inventory.error="저장 진행 중 · 완료 후 다시 열어 주세요.";return false;}
        gift.phase=1;gift.started=ImGui::GetTime();gift.inventory.error="기존 백업 완료 · 게임 저장 준비 중";return false;
    }
    if(gift.phase<0){if(back)ResetGift();return false;}
    if(gift.party!=room||gift.partner!=peer||p["state"].as_string()!="eligible"){
        // Gold keyboard on the peer side suspends their app and the
        // lobby drops them: members flaps to 1 and probe peer is 0.
        // Keep the trade screen (session shows 상대 골드 입력 중)
        // while the typing announcement is fresh or for a short
        // grace; a real party change still ends here after that.
        std::string ps=p["state"].as_string();
        bool flap=(ps=="members"||ps=="migrating")&&gift.phase==3&&
                  gift.party==room;
        if(flap){
            double now=ImGui::GetTime();
            if(!gift.ineligible_since)gift.ineligible_since=now;
            bool typing=gift.view["trade"]["peer_typing"].as_bool();
            if(typing||now-gift.ineligible_since<20)return true;
        }
        gift_save_cancel();gift.phase=-1;gift.inventory.loaded=false;
        gift.inventory.error="파티 변경 · 저장 종료 후 메뉴를 다시 열어 주세요.";return false;
    }
    gift.ineligible_since=0;
    if(gift.phase==3)return true;
    int s=gift_save_state();
    if(s==GS_WAIT && back){ResetGift();return false;}
    if(s==GS_WAIT||s==GS_START||s==GS_RUN){
        gift.inventory.error="게임 자동 저장 중 · 종료하지 마세요.";
        if(ImGui::GetTime()-gift.started>25){
            gift_save_cancel();gift.phase=-1;gift.inventory.error="저장 지연 · 거래 중지 · 저장 중 종료 금지";
        }
        return false;
    }
    if(s==GS_DONE){
        gift.inventory=dcp::gift::VerifiedGift(gift_save_slot(),gift_save_expected());
        if(gift.inventory.loaded){gift.phase=3;return true;}
    }else{
        gift.inventory.error=s==GS_LOCATION?"마굿간 또는 성문에서 다시 열어 주세요.":
            s==GS_BUSY?"이동 또는 다른 저장 완료 후 다시 열어 주세요.":
            s==GS_TIMEOUT?"저장 응답 없음 · 거래 중지":
            s==GS_ENGINE?"게임 저장 기능 확인 실패 · 거래 중지":
            s==GS_CHANGED?"저장 도중 화면 변경 · 거래 중지":"게임 저장 실패 · 거래 중지";
    }
    gift.phase=-1;return false;
}
bool HandleGift(){
    if(!gift.open)return false;
    auto key=[](ImGuiKey k){return ImGui::IsKeyPressed(k,false);};
    bool a=key(ImGuiKey_GamepadFaceDown)||key(ImGuiKey_Enter);
    bool b=key(ImGuiKey_GamepadFaceRight)||key(ImGuiKey_Escape);
    int x=int(key(ImGuiKey_GamepadDpadRight))-int(key(ImGuiKey_GamepadDpadLeft));
    int y=int(key(ImGuiKey_GamepadDpadDown))-int(key(ImGuiKey_GamepadDpadUp));
    if(!prepare_gift(b))return true;
    auto previous=gift.state();
    gift.view=dcp::online::gift_sync();
    const auto state=gift.state();
    if(previous!=state){
        gift.picking=false;gift.status.clear();gift.status_red=false;
        return true;
    }
    // Trade finished: refresh the inventory snapshot and clear the offer.
    if(gift.trade_phase()=="done"&&!gift.done_seen){
        gift.done_seen=true;gift.sel.clear();gift.gold_offer=0;gift.focus=0;
        auto fresh=dcp::gift::Load();
        if(fresh.loaded)gift.inventory=std::move(fresh);
        gift.status="거래 완료 · 창고를 확인하세요.";gift.status_red=false;
    }
    if(gift.trade_phase()!="done")gift.done_seen=false;
    // Auto-select the only peer so the trade screen opens directly.
    if(state=="ready"&&!gift.peer&&gift.view["peers"].items().size()==1)
        gift.peer=gift.view["peers"].items()[0]["account"].as_u64();
    if(b){
        // Recorded/applied/failed trades persist on disk and resume on
        // reopen; B must always be a safe exit, never a trap.
        std::string tphase=gift.trade_phase();
        if(tphase=="recorded"||tphase=="applied"||tphase=="failed"||tphase=="done"){
            ResetGift();return true;
        }
        if(gift.picking){gift.picking=false;}
        else if(gift.trade_capable()&&(gift.view["trade"]["my_locked"].as_bool()||
                                       gift.view["trade"]["my_confirm"].as_bool())){
            GiftJson q;q.set("action","trade_cancel");
            gift.view=dcp::online::gift_sync(std::move(q));
            gift.status="제안/확인을 취소했어요.";gift.status_red=false;
        }
        else ResetGift();
        return true;
    }
    if(!gift.inventory.loaded || state!="ready")return true;
    auto& bags=gift.inventory.bags;
    if(bags.empty())return true;
    if(gift.picking){
        int jump=int(key(ImGuiKey_GamepadR1))-int(key(ImGuiKey_GamepadL1));

        if(x||jump){
            bool warehouse=bags[gift.bag].character==16;
            int first=0;while(first<int(bags.size())&&bags[first].character!=16)++first;
            int offset=warehouse?first:0, n=warehouse?int(bags.size())-first:first;
            if(n<=0)return true;
            int width=warehouse?50:9, i=gift.bag-offset;
            gift.bag=offset+(jump?(i-i%width+jump*width+n)%n:i/width*width+(i%width+x+width)%width);
            gift.cursor=0;gift.status.clear();gift.status_red=false;
        }else if(y){gift.cursor=(gift.cursor+y+10)%10;gift.status.clear();gift.status_red=false;}
        else if(a){
            auto& bag=bags[gift.bag];
            dcp::gift::Position pos{bag.data,bag.character,bag.bag,gift.cursor};
            if(gift.selected(pos)){
                gift.sel.toggle(PartyMenu::cell_key(pos));
                gift.send_trade_set();
                gift.status="제안에서 뺐어요 ("+std::to_string(gift.sel.count)+"/3)";gift.status_red=false;
            }else if(!dcp::gift::offer_mode_trade(bag,gift.cursor,true)){
                const auto& row=bag.rows[gift.cursor];
                if(row.kind==dcgift::Kind::Unknown)gift.status=std::string(dcgift::BlockReason(row))+" · 불가";
                else if(row.kind==dcgift::Kind::Worn)gift.status="착용 중 · 해제 후 다시 여세요.";
                else gift.status="거래할 수 없는 칸입니다.";
                gift.status_red=true;
            }else if(gift.sel.toggle(PartyMenu::cell_key(pos))==0){
                gift.status="제안은 최대 3개까지예요.";gift.status_red=true;
            }else{
                gift.send_trade_set();
                if(!gift.status.empty()){
                    // Backend rejected (e.g. abnormal item, no dev key):
                    // undo the selection so UI and proposal stay in sync.
                    gift.sel.toggle(PartyMenu::cell_key(pos));
                }else{
                    gift.status="제안에 넣었어요 ("+std::to_string(gift.sel.count)+"/3) · B 거래 화면";
                    gift.status_red=false;
                }
            }
            return true;
        }
        return true;
    }
    const auto& peers=gift.view["peers"].items();
    int n=int(peers.size()),i=-1;
    for(int j=0;j<n;j++)if(peers[j]["account"].as_u64()==gift.peer)i=j;
    if(i<0)gift.peer=0;
    if(x && n){gift.peer=peers[i<0?(x>0?0:n-1):(i+n+x)%n]["account"].as_u64();return true;}
    const bool trade_screen=gift.trade_capable()&&state=="ready"&&gift.peer;
    if(trade_screen&&!gift.picking){
        // Trade main screen input. Once recorded, only B (close) works.
        // 제안/확인 buttons stack vertically, so up/down moves between
        // them like the rows above.
        std::string tphase=gift.trade_phase();
        if(tphase=="recorded"||tphase=="applied"||tphase=="failed")return true;
        if(y)gift.focus=(gift.focus+y+10)%10;
        if((key(ImGuiKey_GamepadFaceUp)||key(ImGuiKey_GamepadFaceLeft))&&
           gift.view["trade"]["my_confirm"].as_bool()){
            gift.status="확인 후에는 목록을 바꿀 수 없어요. 확인을 먼저 취소하세요.";gift.status_red=true;
            return true;
        }
        if(key(ImGuiKey_GamepadFaceUp)||key(ImGuiKey_GamepadFaceLeft)){
            bool warehouse=key(ImGuiKey_GamepadFaceLeft);
            auto fresh=dcp::gift::VerifiedGift(gift_save_slot(),gift_save_expected());
            const int first=fresh.startPage(warehouse);
            if(first<0||gift.resume){
                gift.phase=-1;gift.inventory.loaded=false;
                gift.inventory.error="현재 DATA 확인 실패 · 닫고 다시 여세요.";
                return true;
            }
            gift.inventory=std::move(fresh);
            gift.bag=first;gift.cursor=0;gift.picking=true;
            gift.status.clear();gift.status_red=false;
            return true;
        }
        if(a){
            if(gift.focus<=3&&gift.view["trade"]["my_confirm"].as_bool()){
                gift.status="확인 후에는 목록을 바꿀 수 없어요. 확인을 먼저 취소하세요.";gift.status_red=true;
            }else if(gift.focus<3){
                auto fresh=dcp::gift::VerifiedGift(gift_save_slot(),gift_save_expected());
                const int first=fresh.startPage(true);
                if(first<0||gift.resume){
                    gift.phase=-1;gift.inventory.loaded=false;
                    gift.inventory.error="현재 DATA 확인 실패 · 닫고 다시 여세요.";
                    return true;
                }
                gift.inventory=std::move(fresh);
                gift.bag=first;gift.cursor=0;gift.picking=true;
                gift.status.clear();gift.status_red=false;
            }else if(gift.focus==3){
                // Real number-pad keyboard; fall back to dpad steps only
                // if the keyboard cannot be shown at all.
                // Announce before the applet suspends us, so the
                // peer shows 상대 골드 입력 중 instead of the
                // member-count warning when the lobby drops us.
                {GiftJson q;q.set("action","trade_typing");q.set("on",true);
                 gift.view=dcp::online::gift_sync(std::move(q));}
                char typed[16]={};
                std::string initial=std::to_string(gift.gold_offer);
                std::string header="보낼 골드 (보유 "+std::to_string(gift.inventory.gold)+")";
                int r=::nx_platform_keyboard_digits(initial.c_str(),header.c_str(),
                    8,typed,sizeof(typed));
                if(r==1){
                    int64_t g=typed[0]?std::atoll(typed):0;
                    g=std::clamp<int64_t>(g,0,std::min<uint32_t>(gift.inventory.gold,99999999u));
                    gift.gold_offer=uint32_t(g);
                    gift.send_trade_set();
                }else{
                    GiftJson q;q.set("action","trade_typing");q.set("on",false);
                    gift.view=dcp::online::gift_sync(std::move(q));
                    if(r==0){gift.status="키보드를 열 수 없어요.";gift.status_red=true;}
                }
            }else if(gift.focus==8){
                GiftJson q;q.set("action","trade_propose");
                q.set("on",!gift.view["trade"]["my_locked"].as_bool());
                gift.view=dcp::online::gift_sync(std::move(q));
                gift.status=gift.view["trade"]["error"].as_string();
                gift.status_red=!gift.status.empty();
                if(gift.status.empty())
                    gift.status=gift.view["trade"]["my_locked"].as_bool()?
                        "제안했어요. 양쪽 다 제안하면 확인할 수 있어요.":"제안을 취소했어요.";
            }else if(gift.focus==9){
                GiftJson q;q.set("action","trade_confirm");
                q.set("on",!gift.view["trade"]["my_confirm"].as_bool());
                gift.view=dcp::online::gift_sync(std::move(q));
                gift.status=gift.view["trade"]["error"].as_string();
                gift.status_red=!gift.status.empty();
            }
            return true;
        }
        if(x&&gift.view["peers"].items().size()>1){
            const auto& peers=gift.view["peers"].items();
            int n=int(peers.size()),i=0;
            for(int j=0;j<n;j++)if(peers[j]["account"].as_u64()==gift.peer)i=j;
            gift.peer=peers[(i+n+x)%n]["account"].as_u64();
            gift.sel.clear();gift.gold_offer=0;gift.send_trade_set();
        }
        return true;
    }
    return true;
}
void DrawGift(float em){
    if(!gift.open) return;
    auto* draw=ImGui::GetForegroundDrawList();
    const auto screen=ImGui::GetIO().DisplaySize;
    const float W=screen.x,H=screen.y;
    if(W<=0 || H<=0) return;
    em=std::clamp(em,H/32.f,H/30.f);
    const auto gold=IM_COL32(244,202,138,255),ivory=IM_COL32(252,246,226,255),dim=IM_COL32(216,204,188,255),
        red=IM_COL32(255,96,88,255); // bright red: block/abnormal reasons
    ImFont* font=ImGui::GetFont();
    auto line=[&](float x,float y,float end,float scale,ImU32 color,const std::string& s){
        if(s.empty())return;
        float size=em*scale;
        const float width=font->CalcTextSizeA(size,FLT_MAX,0,s.c_str()).x;
        if(width>(end-x)*W) size*=(end-x)*W/width;
        draw->AddText(font,size,{x*W,y*H},color,s.c_str());
    };
    // Two segments on one line (base + coloured suffix), shrunk as one.
    auto line2=[&](float x,float y,float end,float scale,ImU32 c1,const std::string& s1,
                   ImU32 c2,const std::string& s2){
        if(s1.empty()&&s2.empty())return;
        float size=em*scale;
        const float w1=font->CalcTextSizeA(size,FLT_MAX,0,s1.c_str()).x;
        const float w2=font->CalcTextSizeA(size,FLT_MAX,0,s2.c_str()).x;
        if(w1+w2>(end-x)*W) size*=(end-x)*W/(w1+w2);
        const float sw1=font->CalcTextSizeA(size,FLT_MAX,0,s1.c_str()).x;
        if(!s1.empty())draw->AddText(font,size,{x*W,y*H},c1,s1.c_str());
        if(!s2.empty())draw->AddText(font,size,{x*W+sw1,y*H},c2,s2.c_str());
    };
    draw->AddRectFilled({0,0},screen,IM_COL32(10,8,12,248));
    draw->AddRectFilled({W*.1f,H*.05f},{W*.9f,H*.95f},IM_COL32(30,24,22,255),5);
    draw->AddRect({W*.1f,H*.05f},{W*.9f,H*.95f},gold,5.f,2.f,ImDrawFlags_None);
    draw->AddLine({.14f*W,.146f*H},{.86f*W,.146f*H},IM_COL32(116,91,54,200),1.5f);
    draw->AddLine({.14f*W,.833f*H},{.86f*W,.833f*H},IM_COL32(116,91,54,200),1.5f);

    const auto& bags=gift.inventory.bags;
    const auto& v=gift.view;
    const auto state=gift.state();
    // Option detail: one option per line, coloured as in game.
    auto drawOptions=[&](const std::vector<dcgift::OptionLine>& opts,float x,float y0,float step,float scale){
        static const ImU32 cols[]={IM_COL32(252,246,226,255),IM_COL32(244,202,138,255),
            IM_COL32(140,220,150,255),IM_COL32(205,160,255,255),IM_COL32(170,160,150,255)};
        for(size_t i=0;i<opts.size() && i<8;++i)
            line(x,y0+float(i)*step,.86f,scale,cols[std::clamp(opts[i].color,0,4)],"· "+opts[i].text);
    };
    line(.14f,.08f,.54f,1.48f,gold,"파티 거래");
    line(.53f,.09f,.86f,1.f,dim,gift.inventory.loaded?
        "현재 DATA "+std::to_string(gift.inventory.active+1)+" · 골드 "+std::to_string(gift.inventory.gold):"자동 저장 · 즉시 반영");
    if(gift.picking && !bags.empty()){
        const auto& bag=bags[gift.bag];
        line(.14f,.166f,.65f,1.08f,ivory,bag.label+(bag.character==16?" · 저장 순서":""));
        if(bag.pockets.limit()){
            const int capacity=bag.pockets.limit();
            int free=0;
            for(int i=0;i<10;i++) if(dcp::gift::free_for_review(bag,i))++free;
            const std::string total=capacity?("빈칸 "+std::to_string(free)+" / "+std::to_string(capacity)):"개방 수 미확인";
            line(.714f,.166f,.86f,.95f,free?gold:dim,total);
        }
        for(int i=0;i<10;++i){
            const auto& row=bag.rows[i]; const float y=.232f+i*.052f;
            const auto col=dcp::gift::offer_mode_trade(bag,i,true)?ivory:dim;
            if(i==gift.cursor) draw->AddRectFilled({W*.13f,H*(y-.009f)},{W*.5f,H*(y+.035f)},IM_COL32(86,62,40,255),4);
            line(.145f,y,.19f,1.f,gold,std::to_string(i+1));
            const bool uncertain=row.kind==dcgift::Kind::Empty && i>=7 && !bag.pockets.available(i+1);
            bool marked=gift.selected({bag.data,bag.character,bag.bag,i});
            line(.205f,y,.5f,1.f,marked?gold:(i==gift.cursor?gold:col),
                 uncertain?(bag.pockets.limit()?"잠김":"개방 여부 미확인")
                          :(marked?"✓ ":"")+GiftName(row));
        }
        {
            const auto& row=bag.rows[gift.cursor];
            draw->AddLine({W*.515f,H*.2f},{W*.515f,H*.82f},IM_COL32(116,91,54,200),1.5f);
            line(.535f,.21f,.86f,1.15f,gold,GiftName(row));
            {
                // Block/abnormal reason suffix in red, rest unchanged.
                std::string base,suffix;
                if(row.kind==dcgift::Kind::Unknown){
                    base=row.level?"Lv."+std::to_string(row.level)+" · ":"";
                    suffix=std::string(dcgift::BlockReason(row))+" · 불가";
                }else if(row.kind==dcgift::Kind::Worn||row.kind==dcgift::Kind::Unworn){
                    base=std::string(1,row.grade)+"등급  Lv."+std::to_string(row.level)+
                         "  ·  옵션 "+std::to_string(row.count);
                    const char* abnormal=dcgift::AbnormalReason(row.record.data());
                    if(row.kind==dcgift::Kind::Worn)suffix="  착용 중 · 불가";
                    else if(abnormal[0])suffix="  ·  비정상 아이템 · 서명 필요";
                }
                line2(.535f,.255f,.86f,.95f,ivory,base,red,suffix);
            }
            if(row.kind==dcgift::Kind::Worn||row.kind==dcgift::Kind::Unworn){
                line(.535f,.29f,.86f,.95f,dim,GiftDetails(row));
                drawOptions(dcgift::OptionLines(row.record.data()),.535f,.345f,.052f,.95f);
            }else if(row.kind==dcgift::Kind::Unknown)
                drawOptions(dcgift::OptionLines(row.record.data()),.535f,.31f,.052f,.95f);
        }
        line(.14f,.865f,.86f,1.f,ivory,
            "상하  칸     좌우/L R  이동     A  제안 넣기/빼기 ("+std::to_string(gift.sel.count)+"/3)     B  거래 화면");
    }else if(gift.trade_capable()&&state=="ready"&&gift.peer){
        const auto& tr=v["trade"];
        std::string peer_name=v["name"].as_string();
        for(auto& p:v["peers"].items())if(p["account"].as_u64()==gift.peer)peer_name=GiftFriendLabel(p);
        line(.14f,.166f,.86f,1.08f,ivory,peer_name+" 님과 거래");
        auto item_label=[&](const GiftJson& it)->std::string{
            return it["name"].as_string()+"  "+
                std::string(1,"SABCDE"[std::clamp(int(it["grade"].as_int()),0,5)])+
                " Lv."+std::to_string(it["level"].as_int())+
                " 옵션"+std::to_string(it["count"].as_int());
        };
        auto item_marker=[&](const GiftJson& it)->std::string{
            return it["abnormal"].as_bool()?" [비정상 아이템 · 서명 필요]":"";
        };
        auto row=[&](int idx,float y,const std::string& text,ImU32 col,
                     const std::string& suffix=""){
            if(gift.focus==idx){
                draw->AddRectFilled({W*.13f,H*(y-.009f)},{W*.5f,H*(y+.035f)},IM_COL32(96,70,44,255),4);
                draw->AddRect({W*.13f,H*(y-.009f)},{W*.5f,H*(y+.035f)},IM_COL32(255,255,255,255),4.f,1.5f,ImDrawFlags_None);
            }
            line2(.145f,y,.5f,1.f,gift.focus==idx?ivory:col,text,red,suffix);
        };
        line(.14f,.215f,.5f,1.f,gold,"내 제안"+std::string(tr["my_signed"].as_bool()?" (개발자 서명)":""));
        for(int i=0;i<3;i++){
            std::string text=std::to_string(i+1)+". ";
            const bool has=i<int(tr["my_items"].items().size());
            text+=has?item_label(tr["my_items"].items()[i]):"(비어 있음)";
            row(i,.255f+i*.045f,text,has?ivory:dim,
                has?item_marker(tr["my_items"].items()[i]):"");
        }
        row(3,.39f,"내 골드  "+std::to_string(gift.gold_offer)+"  (A 입력)",gold);
        line(.14f,.445f,.5f,1.f,gold,"상대 제안"+std::string(tr["peer_signed"].as_bool()?" (개발자 서명)":""));
        for(int i=0;i<3;i++){
            std::string text=std::to_string(i+1)+". ";
            std::string marker;
            if(i<int(tr["peer_items"].items().size())){
                text+=item_label(tr["peer_items"].items()[i]);
                marker=item_marker(tr["peer_items"].items()[i]);
            }
            else if(i<int(tr["peer_count"].as_int())){
                // PS4NX: a proposal that arrived but cannot be used says why instead of "receiving" forever.
                const int issue=int(tr["peer_issue"].as_int());
                text=issue==2?"(서명 키가 달라 받을 수 없음)":issue==1?"(받을 수 없는 아이템)":"(받는 중…)";
            }
            else text="(비어 있음)";
            const bool refused=text.find("(서명 키")==0||text.find("(받을 수 없는")==0;
            row(4+i,.485f+i*.045f,text,refused?red:text.find("(비어")==0?dim:ivory,marker);
        }
        row(7,.62f,"상대 골드  "+std::to_string(tr["peer_gold"].as_int()),gold);
        std::string phase=tr["phase"].as_string();
        // 제안/확인 stack vertically: white-bordered button box on the
        // left, 나/상대 check states to its right. Up/down moves
        // between them like the rows above.
        struct TradeButton{std::string title,note;bool on=false,ready=true;
                           int mine=-1,peer=-1;}; // -1: show note instead
        TradeButton propose{"제안"},confirm{"확인"};
        if(phase=="recorded"){propose.title="거래 확정";propose.note="저장 반영 중";propose.on=true;
            confirm.note="B 닫기 (기록 보존)";}
        else if(phase=="applied"){propose.title="거래 확정";propose.note="내 저장 완료";propose.on=true;
            confirm.note="상대 확인 중 · B 닫기";}
        else if(phase=="done"){propose.title="거래 완료";propose.note="창고를 확인하세요";propose.on=true;
            confirm.on=true;confirm.note="완료";}
        else if(phase=="failed"){propose.title="거래 보류";propose.note="아래 사유 확인";
            confirm.note="B 닫기";confirm.ready=false;}
        else{
            propose.on=tr["my_locked"].as_bool();
            propose.mine=propose.on?1:0;
            propose.peer=tr["peer_locked"].as_bool()?1:0;
            confirm.ready=tr["both_locked"].as_bool();
            confirm.on=tr["my_confirm"].as_bool();
            if(confirm.ready){
                confirm.mine=confirm.on?1:0;
                confirm.peer=tr["peer_confirm"].as_bool()?1:0;
            }else confirm.note="양쪽 제안 후 가능";
        }
        auto big_button=[&](int idx,float y0,const TradeButton& btn){
            const bool sel=gift.focus==idx;
            const float x0=.13f,x1=.26f,y1=y0+.042f;
            const ImU32 fill=sel?IM_COL32(255,255,255,255):
                btn.on?IM_COL32(38,78,52,255):IM_COL32(44,36,30,255);
            const ImU32 border=!btn.ready?IM_COL32(150,140,128,255):
                btn.on&&!sel?IM_COL32(150,235,175,255):IM_COL32(255,255,255,255);
            draw->AddRectFilled({W*x0,H*y0},{W*x1,H*y1},fill,6);
            draw->AddRect({W*x0,H*y0},{W*x1,H*y1},border,6.f,sel?3.5f:2.5f,ImDrawFlags_None);
            const ImU32 title_col=sel?IM_COL32(24,20,16,255):
                !btn.ready?dim:IM_COL32(255,255,255,255);
            line(x0+.018f,y0+.004f,x1-.01f,1.32f,title_col,(btn.on?"✓ ":"")+btn.title);
            const ImU32 done_col=IM_COL32(150,235,175,255);
            if(btn.mine>=0){
                line(.285f,y0+.008f,.39f,1.05f,btn.mine?done_col:dim,
                     std::string("나 ")+(btn.mine?"✓":"…"));
                line(.405f,y0+.008f,.5f,1.05f,btn.peer?done_col:dim,
                     std::string("상대 ")+(btn.peer?"✓":"…"));
            }else if(!btn.note.empty()){
                line(.285f,y0+.008f,.5f,1.05f,btn.on?done_col:ivory,btn.note);
            }
        };
        big_button(8,.652f,propose);
        big_button(9,.702f,confirm);
        // Peer-state diagnostics, always visible so both screens can
        // be reported exactly when a trade stalls (e.g. W01).
        auto mark=[](bool on){return on?"✓":"…";};
        line(.145f,.756f,.86f,.92f,dim,
             std::string("상대 상태  제안 ")+mark(tr["peer_locked"].as_bool())+
             "  확인 "+mark(tr["peer_confirm"].as_bool())+
             "  기록 "+mark(tr["peer_recorded"].as_bool())+
             "  저장 "+mark(tr["peer_applied"].as_bool())+
             "  최종 "+mark(tr["ack"].as_bool())+
             "   내 상태  기록 "+mark(tr["stored"].as_bool())+
             "  저장 "+mark(tr["applied"].as_bool()));
        // Detail panel for the focused item.
        draw->AddLine({W*.515f,H*.2f},{W*.515f,H*.82f},IM_COL32(116,91,54,200),1.5f);
        const GiftJson* focus_item=nullptr;
        if(gift.focus<3&&gift.focus<int(tr["my_items"].items().size()))
            focus_item=&tr["my_items"].items()[gift.focus];
        if(gift.focus>=4&&gift.focus<7&&gift.focus-4<int(tr["peer_items"].items().size()))
            focus_item=&tr["peer_items"].items()[gift.focus-4];
        if(focus_item){
            const auto& it=*focus_item;
            line(.535f,.21f,.86f,1.15f,gold,it["name"].as_string());
            line2(.535f,.255f,.86f,.95f,ivory,
                 std::string(1,"SABCDE"[std::clamp(int(it["grade"].as_int()),0,5)])+
                 "등급  Lv."+std::to_string(it["level"].as_int())+
                 "  ·  옵션 "+std::to_string(it["count"].as_int()),
                 red,it["abnormal"].as_bool()
                     ?"  ·  비정상 아이템 · 서명 필요"
                     :"");
            line(.535f,.29f,.86f,.95f,dim,
                 "내구도 "+std::to_string(it["current"].as_int()/100)+" / "+
                 std::to_string(it["maximum"].as_int()/100)+
                 "    공격 최소 또는 방어 "+std::to_string(it["attack"].as_int()));
            std::vector<dcgift::OptionLine> opts;
            for(size_t i=0;i<it["options"].items().size();i++)
                opts.push_back({it["options"].items()[i].as_string(),
                    i<it["option_colors"].items().size()?int(it["option_colors"].items()[i].as_int(4)):4});
            drawOptions(opts,.535f,.345f,.052f,.95f);
        }else{
            line(.535f,.21f,.86f,1.f,dim,
                 gift.focus==3?"A를 누르면 숫자 키보드가 열려요.":
                 gift.focus==8?"목록을 정했으면 제안 버튼을 누르세요. 목록을 바꾸면 양쪽 제안이 취소돼요.":
                 gift.focus==9?"양쪽 다 제안한 뒤 확인하면 한 번에 교환돼요.":
                 "아이템을 고르면 옵션이 보여요.");
            if(!tr["error"].as_string().empty())
                line(.535f,.27f,.86f,.95f,red,tr["error"].as_string());
        }
        line(.14f,.865f,.86f,1.f,ivory,
             "상하  이동     A  선택/제안/확인     Y  가방     X  창고     B  닫기");
    }else{

        std::string title,detail,note,prompt="B  닫기";
        std::vector<dcgift::OptionLine> shownOptions;
        if(!gift.inventory.loaded&&!gift.inventory.error.empty()){
            title=gift.inventory.error;
            if(gift.phase==1)prompt="저장 결과 확인 후 거래가 열립니다.";
        }
        else if(state=="version"){
            title="상대 버전이 달라 거래할 수 없어요.";
            note="양쪽 다 새 버전으로 맞춰 주세요.";
        }else if(state=="ready"){
            title=v["peers"].items().empty()?"파티원도 이 메뉴를 열면 목록에 표시됩니다.":"좌우로 파티원을 선택하세요.";
            for(auto& p:v["peers"].items())if(p["account"].as_u64()==gift.peer)title=GiftFriendLabel(p);
            note="자동 저장 확인 완료 · 미착용 장비만 거래 가능";
            prompt="좌우  상대    B  닫기";
        }else if(state=="typing"){
            title="상대 골드 입력 중";
            note="입력이 끝나면 거래 화면으로 돌아와요.";
        }else if(state=="failed"){title="거래 기록 확인 필요";
            note=v["trade"]["error"].as_string();
            if(note.empty())note="party11 기록을 보존하고 양쪽 상태를 확인하세요.";}
        else if(state=="disabled")title="파티원과 직접 연결 또는 중계 연결 대기 중";
        else if(state=="offline")title="온라인 연결 대기 중";
        else if(state=="noroom")title="비밀번호 방에 입장해 주세요.";
        else if(state=="unlocked")title="비밀번호 확인 실패 · 비밀번호 방을 새로 만들어 주세요.";
        else if(state=="members")title="파티원 "+std::to_string(v["members"].as_int())+"명 · 정확히 두 명일 때 거래할 수 있어요.";
        else if(state=="migrating")title="방장과 파티원 정보 갱신 중";
        else if(state=="boss")title="보스전이 끝난 후 다시 열어 주세요.";
        else if(state=="identity")title="파티원 계정 확인 대기 중";
        else title=state.empty()?"접속 확인 중…":"요청 상태를 다시 확인하고 있어요.";
        line(.14f,.2f,.86f,1.2f,ivory,title);
        line(.14f,.28f,.86f,1.3f,gold,detail);
        drawOptions(shownOptions,.145f,.36f,.048f,1.f);
        line(.14f,.735f,.86f,1.f,state=="failed"?red:ivory,note);
        line(.14f,.865f,.86f,1.f,ivory,prompt);
    }
    line(.14f,.778f,.86f,1.f,gift.status_red?red:gold,gift.status);
}
