// Friend invitation UX. No live writes. Uses only a server advertising friend_gift.
namespace {
using GiftJson=dcp::net::Json;
struct PartyMenu {
    bool open=false, picking=false, receiving=false, confirm=false;
    int bag=0,cursor=0,chosen_bag=-1,chosen_cell=-1;
    int phase=0;
    double started=0;
    uint64_t party=0,partner=0;
    bool resume=false;
    uint64_t peer=0;
    dcp::gift::Inventory inventory;
    GiftJson view;
    std::string status;
    std::string state()const{return view["state"].as_string();}
    bool findSpace(int direction){
        const auto& bags=inventory.bags;
        int start=direction?bags[bag].data:(bags[bag].character==16?bags[bag].data:0);
        for(int k=0;k<3;k++){
            int d=(start+(direction?direction*(k+1):k)+6)%3;
            int slot=dcp::gift::first_space(inventory,d);
            if(slot<0)continue;
            for(int i=0;i<int(bags.size());++i)if(bags[i].character==16&&bags[i].data==d&&bags[i].bag==slot/10){
                bag=i;cursor=slot%10;status.clear();return true;
            }
        }
        status="저장된 창고에 빈칸 없음 · B 거절";return false;
    }
    void action(const char* name){
        GiftJson q; q.set("action",name); q.set("id",view["id"]);
        if(confirm){
            q.set("revision",inventory.revision);
            const auto& here=inventory.bags[bag];
            q.set("data",here.data);q.set("character",here.character);q.set("bag",here.bag);q.set("cell",cursor);
        }
        view=dcp::online::gift_sync(std::move(q));
        picking=confirm=false;
    }
};
PartyMenu gift;
std::string GiftName(const dcgift::Row& row){
    using dcgift::Kind;
    switch(row.kind){
    case Kind::Empty:return "빈칸";
    case Kind::Skill:return "스킬";
    case Kind::Unknown:return "미확인";
    default:return std::string(row.name);
    }
}
std::string GiftInfo(const dcgift::Row& row){
    using dcgift::Kind;
    if(row.kind!=Kind::Worn && row.kind!=Kind::Unworn) return "";
    return std::string(1,row.grade)+"등급  Lv."+std::to_string(row.level)+"  ·  옵션 "+std::to_string(row.count)+(row.kind==Kind::Worn?"  착용 중 · 불가":"");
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
        gift_save_cancel();gift.phase=-1;gift.inventory.loaded=false;
        gift.inventory.error="파티 변경 · 저장 종료 후 메뉴를 다시 열어 주세요.";return false;
    }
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
    auto old=gift.view["id"].as_string(),previous=gift.state();
    gift.view=dcp::online::gift_sync();
    const auto state=gift.state();
    const bool pending=state=="pending";
    gift.receiving=pending && gift.view["receiving"].as_bool();
    if(previous!=state || old!=gift.view["id"].as_string()){
        gift.picking=gift.confirm=false;gift.status.clear();
        if(state!="ready")gift.chosen_bag=-1;
        return true;
    }
    if(state=="reserved"||state=="debit"||state=="reboot"||state=="release")return true;
    if(b){
        if(gift.confirm){gift.confirm=false;gift.picking=false;}
        else if(gift.picking)gift.picking=false;
        else if(pending)gift.action(gift.receiving?"decline":"cancel");
        else ResetGift();
        return true;
    }
    if(!gift.inventory.loaded || (!gift.receiving && state!="ready"))return true;
    auto& bags=gift.inventory.bags;
    if(bags.empty())return true;
    if(gift.confirm){
        if(x){gift.findSpace(x);return true;}
        if(a){
            auto v=dcp::gift::Load();
            const auto& current=bags[gift.bag];
            const auto* match=dcp::gift::lookup(v,{current.data,current.character,current.bag,gift.cursor});
            if(!match || match->character!=16 || v.revision!=gift.inventory.revision || !dcp::gift::free_for_review(*match,gift.cursor)){
                gift.action("decline");return true;
            }
            gift.action("accept");
        }
        return true;
    }
    if(gift.picking){
        int jump=int(key(ImGuiKey_GamepadR1))-int(key(ImGuiKey_GamepadL1));

        if(x||jump){
            bool warehouse=bags[gift.bag].character==16;
            int first=0;while(first<int(bags.size())&&bags[first].character!=16)++first;
            int offset=warehouse?first:0, n=warehouse?int(bags.size())-first:first;
            if(n<=0)return true;
            int width=warehouse?50:9, i=gift.bag-offset;
            gift.bag=offset+(jump?(i-i%width+jump*width+n)%n:i/width*width+(i%width+x+width)%width);
            gift.cursor=0;gift.status.clear();
        }else if(y){gift.cursor=(gift.cursor+y+10)%10;gift.status.clear();}
        else if(a){
            auto& bag=bags[gift.bag];

            if(gift.receiving ? !dcp::gift::free_for_review(bag,gift.cursor) : !dcp::gift::offer_mode(bag,gift.cursor)){
                gift.status=gift.receiving?"열린 빈칸을 선택하세요.":"미착용 장비만 가능 · 착용 해제 후 메뉴를 다시 여세요.";return true;
            }
            gift.picking=false;gift.status.clear();
            if(gift.receiving)gift.confirm=true;
            else {gift.chosen_bag=gift.bag;gift.chosen_cell=gift.cursor;}
        }
        return true;
    }
    if(gift.receiving){if(a)gift.confirm=gift.findSpace(0);return true;}
    const auto& peers=gift.view["peers"].items();
    int n=int(peers.size()),i=-1;
    for(int j=0;j<n;j++)if(peers[j]["account"].as_u64()==gift.peer)i=j;
    if(i<0)gift.peer=0;
    if(x && n){gift.peer=peers[i<0?(x>0?0:n-1):(i+n+x)%n]["account"].as_u64();return true;}
    if(key(ImGuiKey_GamepadFaceUp)||key(ImGuiKey_GamepadFaceLeft)){
        bool warehouse=key(ImGuiKey_GamepadFaceLeft);
        for(int i=0;i<int(bags.size());++i)if((bags[i].character==16)==warehouse){
            gift.bag=i;gift.cursor=0;gift.picking=true;gift.status.clear();break;
        }
        return true;
    }
    if(a && gift.peer && gift.chosen_bag>=0){
        const auto& bag=bags[gift.chosen_bag];
        auto v=dcp::gift::Load();
        int cell=gift.chosen_cell;
        const auto* match=dcp::gift::lookup(v,{bag.data,bag.character,bag.bag,cell});
        const auto& r=bag.rows[cell];

        if(!match || v.revision!=gift.inventory.revision || match->rows[cell]!=r || !dcp::gift::offer_mode(*match,cell)){
            gift.status="저장 정보가 바뀌었어요. 메뉴를 다시 열어 주세요.";return true;
        }
        GiftJson q=GiftJson::Object();
        q.set("action","offer"); q.set("to",std::to_string(gift.peer)); q.set("item",dcgift::load32(r.record.data()+64)&0x1ffffffu); q.set("grade",r.record[83]); q.set("count",r.count); q.set("level",r.level); q.set("attack",r.record[80]); q.set("current",r.current); q.set("maximum",r.maximum);
        q.set("data",bag.data);q.set("character",bag.character);q.set("bag",bag.bag);q.set("cell",cell);
        q.set("revision",v.revision);
        gift.view=dcp::online::gift_sync(std::move(q));gift.chosen_bag=-1;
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
    const auto gold=IM_COL32(244,202,138,255),ivory=IM_COL32(252,246,226,255),dim=IM_COL32(198,185,171,255);
    ImFont* font=ImGui::GetFont();
    auto line=[&](float x,float y,float end,float scale,ImU32 color,const std::string& s){
        if(s.empty())return;
        float size=em*scale;
        const float width=font->CalcTextSizeA(size,FLT_MAX,0,s.c_str()).x;
        if(width>(end-x)*W) size*=(end-x)*W/width;
        draw->AddText(font,size,{x*W,y*H},color,s.c_str());
    };
    draw->AddRectFilled({0,0},screen,IM_COL32(10,8,12,248));
    draw->AddRectFilled({W*.1f,H*.05f},{W*.9f,H*.95f},IM_COL32(30,24,22,255),5);
    draw->AddRect({W*.1f,H*.05f},{W*.9f,H*.95f},gold,5.f,2.f,ImDrawFlags_None);
    draw->AddLine({.14f*W,.146f*H},{.86f*W,.146f*H},IM_COL32(116,91,54,200),1.5f);
    draw->AddLine({.14f*W,.833f*H},{.86f*W,.833f*H},IM_COL32(116,91,54,200),1.5f);

    const bool rx=gift.receiving;
    const auto& bags=gift.inventory.bags;
    const auto& v=gift.view;
    const auto state=gift.state();
    line(.14f,.08f,.54f,1.48f,gold,"파티 선물");
    line(.53f,.09f,.86f,1.f,dim,"10  /  자동 저장 · 즉시 반영");
    if(gift.picking && !bags.empty()){
        const auto& bag=bags[gift.bag];
        line(.14f,.166f,.65f,1.08f,ivory,bag.label);
        if(rx || bag.pockets.limit()){
            const int capacity=bag.pockets.limit();
            int free=0;
            for(int i=0;i<10;i++) if(dcp::gift::free_for_review(bag,i))++free;
            const std::string total=capacity?("빈칸 "+std::to_string(free)+" / "+std::to_string(capacity)):"개방 수 미확인";
            line(.714f,.166f,.86f,.95f,free?gold:dim,total);
        }
        for(int i=0;i<10;++i){
            const auto& row=bag.rows[i]; const float y=.232f+i*.052f;
            const auto col=(rx?dcp::gift::free_for_review(bag,i):(dcp::gift::offer_mode(bag,i)))?ivory:dim;
            if(i==gift.cursor) draw->AddRectFilled({W*.13f,H*(y-.009f)},{W*.87f,H*(y+.035f)},IM_COL32(86,62,40,255),4);
            line(.145f,y,.19f,1.f,gold,std::to_string(i+1));
            const bool uncertain=row.kind==dcgift::Kind::Empty && (rx || i>=7) && !bag.pockets.available(i+1);
            line(.205f,y,.52f,1.f,i==gift.cursor?gold:col,uncertain?(bag.pockets.limit()?"잠김":"개방 여부 미확인"):GiftName(row));
            line(.54f,y,.855f,.97f,col,GiftInfo(row));
        }
        line(.14f,.865f,.86f,1.f,ivory,bag.character==16?"L R  DATA     좌우  페이지     상하  칸     A  선택     B  뒤로":"L R  캐릭터     좌우  가방     상하  칸     A  선택     B  뒤로");
    }else{

        std::string title,detail,note,prompt="B  닫기";
        if(!gift.inventory.loaded&&!gift.inventory.error.empty()){
            title=gift.inventory.error;
            if(gift.phase==1)prompt="저장 결과 확인 후 거래가 열립니다.";
        }
        else if(state=="pending"){
            const auto id=v["item"].as_int();
            title=v["name"].as_string()+(rx?" 님이 보낸 요청":" 님의 응답 대기 중");
            if(id>=187 && id<=488)detail=std::string(dcgift::names[id-187])+"  "+std::string(1,"SABCDE"[v["grade"].as_int()])+"  Lv."+std::to_string(v["level"].as_int())+
                "  ·  옵션 "+std::to_string(v["count"].as_int())+"  ·  내구도 "+std::to_string(v["current"].as_int()/100);
            if(gift.confirm){
                note="DATA "+std::to_string(bags[gift.bag].data+1)+" 창고에 자동 보관 · "+std::to_string(bags[gift.bag].bag*10+gift.cursor+1)+"번 칸";
                prompt="좌우  DATA 변경     A  수락     B  뒤로";
            }else prompt=rx?"A  창고 확인     B  거절":"B  요청 취소";
        }else if(state=="ready"){
            title=v["peers"].items().empty()?"파티원도 이 메뉴를 열면 목록에 표시됩니다.":"좌우로 파티원을 선택하세요.";
            for(auto& p:v["peers"].items())if(p["account"].as_u64()==gift.peer)title=GiftFriendLabel(p);
            if(gift.chosen_bag>=0){
                const auto& bag=bags[gift.chosen_bag];const auto& row=bag.rows[gift.chosen_cell];
                detail=GiftName(row)+"   "+GiftInfo(row)+"   "+GiftDetails(row);note=bag.label+" · "+std::to_string(gift.chosen_cell+1)+"번 칸";
            }
            if(gift.chosen_bag<0)note="자동 저장 확인 완료 · 미착용 장비만 선물 가능";
            prompt="좌우  상대    Y  가방    X  창고    A  보내기    B  닫기";
        }else if(state=="reserved"){title="수락 완료 · 상대 저장 확인 중";prompt="선물 메뉴를 열어 두세요.";}
        else if(state=="debit"){title="보낼 장비 반영 및 저장 중";prompt="게임을 종료하지 마세요.";}
        else if(state=="release"){title="보낸 장비 저장 완료 · 상대 창고 저장 중";prompt="선물 메뉴를 열어 두세요.";}
        else if(state=="reboot"){title="창고에 장비 저장 중";prompt="게임을 종료하지 마세요.";}
        else if(state=="received"){title="창고 저장 완료";note="상대가 전송 완료를 확인한 뒤 B로 닫으세요.";}
        else if(state=="ack"){title="전송 완료 · 상대 창고 저장 확인";note="B로 닫고 다시 열면 다음 선물이 가능합니다.";}
        else if(state=="hold"){title="저장 확인 보류 · 장비를 변경하지 마세요.";note="저장 종료 후 기록을 보존하고 상태를 확인하세요.";}
        else if(state=="legacy")title="이전 착용 장비 예약 보류 · 09.1에서 마무리하세요.";
        else if(state=="failed")title="장비, 창고, SD 여유 공간 또는 거래 기록 확인 필요";
        else if(state=="decline")title="요청을 거절했습니다.";
        else if(state=="cancel")title="요청이 취소됐습니다.";
        else if(state=="disabled")title="파티원과 직접 연결 또는 중계 연결 대기 중";
        else if(state=="offline")title="온라인 연결 대기 중";
        else if(state=="noroom")title="비밀번호 방에 입장해 주세요.";
        else if(state=="unlocked")title="비밀번호 확인 실패 · 비밀번호 방을 새로 만들어 주세요.";
        else if(state=="members")title="파티원 "+std::to_string(v["members"].as_int())+"명 · 정확히 두 명일 때 거래할 수 있어요.";
        else if(state=="migrating")title="방장과 파티원 정보 갱신 중";
        else if(state=="boss")title="보스전이 끝난 후 다시 열어 주세요.";
        else if(state=="identity")title="파티원 계정 확인 대기 중";
        else title=state.empty()?"접속 확인 중…":"요청 상태를 다시 확인하고 있어요.";
        line(.14f,.26f,.86f,1.2f,ivory,title);
        line(.14f,.42f,.86f,1.3f,gold,detail);
        line(.14f,.57f,.86f,1.f,ivory,note);
        line(.14f,.865f,.86f,1.f,ivory,prompt);
    }
    line(.14f,.778f,.86f,1.f,gold,gift.status);
}
