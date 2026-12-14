namespace dcp::online {
namespace pg {
enum Code : uint8_t { Hello=1, Offer, Accepted, Debit, Release, Received, Reject, Cancel };
inline void put(Body& b,int off,uint64_t v){for(int i=0;i<8;i++)b[off+i]=uint8_t(v>>(8*i));}
inline uint64_t get(const Body& b,int off){uint64_t v=0;for(int i=7;i>=0;i--)v=(v<<8)|b[off+i];return v;}
struct Link {
    uint64_t room=0,me=0,other=0,nonce=0,remote=0,last=0,seen=0,start=0;
    std::weak_ptr<net::PeerSocket> socket;
    uint32_t revision=0;
    Ticket t{};
    bool stored=false,applied=false,released=false,ack=false,incoming=false,failed=false;
    Code code=Hello;
    void clear(){
        if(auto s=socket.lock()){std::vector<Body> discard;s->gift_io(0,nullptr,discard);}
        *this=Link{};
    }
    void begin(std::shared_ptr<net::PeerSocket> s,uint64_t r,uint64_t a,uint64_t b){
        clear();socket=s;room=r;me=a;other=b;nonce=net::random_u64();
        if(exists(base()+"ticket")){
            stored=load(t);
            if(stored && t.self==me && marked(t,"applied") && marked(t,t.sender?"ack":"released")){
                if(!retire(t)){failed=true;return;}
                stored=false;t={};return;
            }
            if(!stored || t.self!=me||t.peer!=other){failed=true;return;}
            applied=marked(t,"applied");released=marked(t,"released");
            if(t.sender>1&&!applied){failed=true;return;}
            if(t.sender)code=applied?Release:Debit;
            else code=applied?Received:Accepted;
        }
    }
    Body packet()const{
        Body p{};p[0]=9;p[3]=10;p[1]=code;p[2]=t.klass;
        put(p,4,room);put(p,12,nonce);put(p,20,remote);put(p,28,t.id);
        if(code==Offer)std::copy(t.item.begin(),t.item.end(),p.begin()+36);
        if(t.id){auto hash=net::sha256(t.item.data(),84);std::copy_n(hash.begin(),8,p.begin()+120);}
        return p;
    }
    void receive(const Body& b,uint64_t now){
        if(b[3]!=10||b[0]!=9||get(b,4)!=room || !get(b,12) || b[1]<Hello || b[1]>Cancel)return;
        if(!remote)remote=get(b,12);
        if(remote!=get(b,12)){
            if(now-seen<3000)return;
            if(!stored && (incoming||code==Offer)){code=Cancel;incoming=false;}
            remote=get(b,12);seen=0;
        }
        if(get(b,20)!=nonce)return;
        seen=now;
        uint64_t id=get(b,28);if(!id)return;
        // Recover a lost final acknowledgement even after restarting the recipient.
        if(!stored && !incoming && code==Hello && b[1]==Release){
            Ticket old{};auto dir=history(id)+"/";
            if(load(old,dir)&&old.id==id&&!old.sender&&old.peer==other&&old.self==me&&
               readfile(dir+"applied")==seal(old)&&readfile(dir+"released")==seal(old)){
                Link reply;reply.t=old;reply.code=Received;reply.room=room;reply.nonce=nonce;reply.remote=remote;
                auto out=reply.packet();std::vector<Body> ignored;
                if(auto s=socket.lock())s->gift_io(other,&out,ignored);
            }
            return;
        }
        if(!stored && !incoming && code==Hello && b[1]==Offer && b[2]<=6 && !exists(history(id))){
            Cell item{};std::copy_n(b.begin()+36,84,item.begin());
            if(!eligible(item))return;
            auto digest=net::sha256(item.data(),84);
            if(!std::equal(digest.begin(),digest.begin()+8,b.begin()+120))return;
            t={};t.self=me;t.peer=other;t.id=id;t.item=item;t.source=t.klass=b[2];
            incoming=true;start=now;return;
        }
        if(id!=t.id)return;
        auto hash=net::sha256(t.item.data(),84);
        if(!std::equal(hash.begin(),hash.begin()+8,b.begin()+120))return;
        if(b[1]==Accepted && code==Offer && !stored && now-start<90000){
            if(b[2]!=6){code=Cancel;return;}
            if(record(t,revision)){stored=true;code=Debit;}else{failed=true;code=Cancel;}
        }else if(b[1]==Release && stored && !t.sender && !released){
            if(mark(t,"released")){released=true;code=Accepted;}else failed=true;
        }else if(b[1]==Received && code==Release && !ack){ack=mark(t,"ack");if(!ack)failed=true;}
        else if(b[1]==Reject && code==Offer)code=Reject;
        else if(b[1]==Cancel && incoming && !stored){incoming=false;code=Cancel;}
    }
    uint64_t disk_wait=0,waiting=0,disk_poll=0;
    Bytes reserved; // the reserved_<id>.dat copy: written once by record(), read once here
    void apply_live(uint64_t now_ms){
        if(!stored||failed||applied||(!t.sender&&!released))return;
        auto state=gift_save_state();
        if(state==GS_WAIT||state==GS_START||state==GS_RUN)return;
        // PS4NX: this runs every frame while the menu is open. Reading the 2 MB save (and the reserved copy) on every
        // frame stalled the game during the 4 s disk wait; the save is polled at most 4 times a second instead.
        if(disk_poll && now_ms-disk_poll<250)return;
        disk_poll=now_ms;
        if(reserved.empty())reserved=readfile(base()+"reserved_"+std::to_string(t.id)+".dat");
        const Bytes& old=reserved;
        auto now=readfile(file());
        if(marked(t,"live10")&&confirmed(t,old,now)){
            if(!mark(t,"applied")){failed=true;return;}
            applied=true;code=t.sender?Release:Received;last=0;return;
        }
        if(gift_transfer_id()==t.id&&state==GS_DONE){
            if(!disk_wait)disk_wait=now_ms;
            if(now_ms-disk_wait<4000)return;
        }
        if(gift_transfer_id()==t.id||now!=old||old.size()!=kSaveFileSize){failed=true;return;}
        auto out=compose(t,old);
        if(out.empty()||!publish(base()+"backup.dat",old)||!mark(t,"live10")){failed=true;return;}
        const auto off=at(t.pos);
        if(!gift_transfer_queue(t.id,old[0x20eb14],t.pos.data,off-t.pos.data*kDataSlotStride,
            gift_inventory_hash(old.data(),t.pos.data),old.data()+off,out.data()+off))failed=true;
    }
    Json view(const std::string& name,uint64_t now){
        Json v;std::string state="ready";
        if(failed)state=stored&&t.sender>1&&!applied?"legacy":stored?"hold":"failed";
        else if(stored){
            if(t.sender)state=applied?(ack?"ack":"release"):"debit";
            else state=applied?"received":released?"reboot":"reserved";
        }else if(code==Reject)state="decline";
        else if(code==Cancel)state="cancel";
        else if(code==Offer||incoming)state="pending";
        else if(seen && now-seen<3500){
            Json entry;entry.set("account",std::to_string(other));entry.set("name",name);
            Json arr=Json::Array();arr.push(entry);v.set("peers",arr);
        }
        v.set("state",state);v.set("name",name);v.set("receiving",incoming&&!stored);
        if(t.id){
            auto item=dcgift::Inspect(t.item.data());
            v.set("id",std::to_string(t.id));v.set("level",item.level);v.set("count",item.count);
            v.set("current",item.current);v.set("item",int(dcgift::load32(t.item.data()+64)&0x1ffffffu));v.set("source",int(t.source));v.set("grade",int(t.item[83]));
        }
        return v;
    }
    Json step(std::shared_ptr<net::PeerSocket> s,uint64_t r,uint64_t a,uint64_t b,const std::string& name,const Json& q,uint64_t now){
        auto act=q["action"].as_string();
        Json off;off.set("state","disabled");
        if(!s||!r||!a||!b||a==b||act=="close"){clear();return off;}
        if(room!=r||me!=a||other!=b||socket.lock()!=s)begin(s,r,a,b);
        if(!nonce||failed){failed=true;return view(name,now);}
        std::vector<Body> inbox;
        if(!s->gift_io(other,nullptr,inbox)){clear();return off;}
        if(!stored && (code==Offer||incoming) && now-start>=90000){code=Cancel;incoming=false;}
        for(auto& p:inbox)receive(p,now);
        auto pos=Position{int(q["data"].as_int(-1)),int(q["character"].as_int(-1)),int(q["bag"].as_int(-1)),int(q["cell"].as_int(-1))};
        if(!stored && !failed && act=="offer" && code==Hello&&!incoming&&q["to"].as_u64()==other && seen && now-seen<3500){
            t={};t.self=me;t.peer=other;t.sender=1;t.id=net::random_u64();t.pos=pos;
            auto bytes=readfile(file());auto inv=DecodeSavedBags(bytes);
            auto* bag=lookup(inv,pos);
            if(!bag||q["revision"].as_int()!=inv.revision||!offer_mode(*bag,pos.cell)){failed=true;return view(name,now);}
            t.source=t.klass=bag->klass;
            t.item=bag->rows[pos.cell].record;

            for(int i=0;i<64;i+=8)t.item[i+2]=t.item[i+3]=0;
            if(!validate(t,bytes,true)){failed=true;return view(name,now);}
            revision=inv.revision;code=Offer;start=now;
        }else if(!stored && t.id && q["id"].as_u64()==t.id){
            if(incoming && act=="accept" && seen && now-seen<3500){
                if(pos.character!=16||!pos.valid()){incoming=false;code=Reject;return view(name,now);}
                t.pos=pos;
                if(q["revision"].as_int(-1)>=0 && record(t,uint32_t(q["revision"].as_int()))){stored=true;code=Accepted;incoming=false;}else {incoming=false;code=Reject;failed=true;}
            }else if(incoming && act=="decline"){code=Reject;incoming=false;}
            else if(code==Offer && act=="cancel")code=Cancel;
        }
        apply_live(now);
        if(stored && ((t.sender&&applied&&!ack)||(!t.sender&&!released))){
            if(!waiting)waiting=now;
            if(now-waiting>60000)failed=true;
        }else waiting=0;
        if(!last||now-last>=450||!act.empty()){
            Body out=packet();last=now;
            if(!s->gift_io(other,&out,inbox)){clear();return off;}
            for(auto& p:inbox)receive(p,now);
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
