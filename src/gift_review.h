#pragma once
// Two local endpoints for reviewing a proposal. No wire format or save writer.
// All receiver coordinates come from the receiver's own view and stay local.
#include <array>
#include <cstdint>
#include <optional>
namespace dcp::gift {
struct Room {
    uint64_t id=0, epoch=0, from=0, to=0;
    bool private_room=false, connected=false, sender_opt_in=false, receiver_opt_in=false;
    bool compatible=false, safe=false;
    bool operator==(const Room&) const=default;
    bool ready() const {
        return id && epoch && from && to && from!=to && private_room && connected &&
            sender_opt_in && receiver_opt_in && compatible && safe;
    }
};
struct Position {
    int data, character, bag, cell;
    bool operator==(const Position&) const=default;
    bool valid() const {
        return data>=0 && data<3 && bag>=0 && ((character==16 && bag<50)||(character>=0 && character<16 && bag<9)) && cell>=0 && cell<10;
    }
};
inline const Bag* lookup(const Inventory& inventory,Position p) {
    if(!inventory.loaded || !p.valid()) return nullptr;
    const Bag* hit=nullptr;
    for(const Bag& b:inventory.bags) if(b.data==p.data && b.character==p.character && b.bag==p.bag){
        if(hit) return nullptr;
        hit=&b;
    }
    return hit;
}
inline bool free_for_review(const Bag& b,int cell){
    return cell>=0 && cell<10 && b.pockets.available(cell+1) && b.rows[cell].kind==dcgift::Kind::Empty;
}
inline int first_space(const Inventory& inv,int data){
    for(const auto& b:inv.bags)if(b.character==16 && b.data==data){
        for(int j=0;j<10;++j)if(free_for_review(b,j))return b.bag*10+j;
    }
    return -1;
}
inline bool can_offer(const Bag& b,int cell){
    if(cell<0 || cell>=10 || !b.pockets.available(cell+1)) return false;
    const auto& row=b.rows[cell];
    return row.kind==dcgift::Kind::Unworn && dcgift::Inspect(row.record.data())==row;
}
inline bool offer_mode(const Bag& b,int cell){
    if(!can_offer(b,cell))return false;
    int id=dcgift::load32(b.rows[cell].record.data()+64)&0x1ffffffu;
    return b.character==16||possible(id,b.klass,b.klass);
}
enum class Phase {Idle, Offered, Choosing, Confirm, Declined, Cancelled, Expired, Invalidated, Reviewed};
struct Snapshot {
    Room room;
    uint64_t now_ms=0;
    const Inventory& source;
    const Inventory& destination;
};
// One per pair in a simulated room. Never infer consent from a friend or a slot index.
class Review {
    Phase phase_=Phase::Idle;
    Room room_{};
    uint64_t last_=0, start_=0, latest_time_=0;
    Position from_{},to_{};
    uint32_t src_revision_=0,dst_revision_=0;
    dcgift::PocketSlots slots_{},source_slots_{};
    dcgift::Row item_{};
    static constexpr uint64_t lifetime=60000;
public:
    Phase phase() const {return phase_;}
    uint64_t id() const {return last_;}
    const dcgift::Row& item() const {return item_;}
    std::optional<Position> source() const {
        if(active() || phase_==Phase::Reviewed)return from_;
        return {};
    }
    std::optional<Position> destination() const {
        if(phase_==Phase::Confirm || phase_==Phase::Reviewed)return to_;
        return {};
    }
    bool active() const {
        return phase_==Phase::Offered || phase_==Phase::Choosing || phase_==Phase::Confirm;
    }
    bool propose(const Snapshot& s,uint64_t actor,uint64_t serial,Position from) {
        if(active() || !s.room.ready() || actor!=s.room.from || serial<=last_) return false;
        const auto* b=lookup(s.source,from);
        if(!b || !can_offer(*b,from.cell)) return false;
        source_slots_=b->pockets;
        item_=b->rows[from.cell];room_=s.room;from_=from;last_=serial;
        start_=latest_time_=s.now_ms;src_revision_=s.source.revision;
        phase_=Phase::Offered;return true;
    }
    bool tick(const Snapshot& s){
        if(!active()) return false;
        const auto* b=lookup(s.source,from_);
        if(s.room!=room_ || !b || s.source.revision!=src_revision_ ||
           source_slots_!=b->pockets || !can_offer(*b,from_.cell) || b->rows[from_.cell]!=item_){
            phase_=Phase::Invalidated;return false;
        }
        if(s.now_ms<latest_time_ || s.now_ms-start_>=lifetime){phase_=Phase::Expired;return false;}
        latest_time_=s.now_ms;
        if(phase_==Phase::Confirm){
            const auto* dest=lookup(s.destination,to_);
            if(!dest || s.destination.revision!=dst_revision_ || slots_!=dest->pockets ||
               !free_for_review(*dest,to_.cell)){
                phase_=Phase::Choosing;
                return false;
            }
        }
        return true;
    }
    bool act(const Snapshot& s,uint64_t actor,uint64_t serial,Phase next,
             std::optional<Position> local_choice={}){
        if(serial!=last_ || !tick(s))return false;
        if(next==Phase::Cancelled && actor==room_.from){phase_=next;return true;}
        if(actor!=room_.to) return false;
        if(next==Phase::Declined){phase_=next;return true;}
        if(next==Phase::Choosing && (phase_==Phase::Offered || phase_==Phase::Confirm)){
            phase_=next;return true;
        }
        if(next==Phase::Confirm && phase_==Phase::Choosing && local_choice){
            const auto* bag=lookup(s.destination,*local_choice);
            if(!bag || !free_for_review(*bag,local_choice->cell))return false;
            to_=*local_choice; slots_=bag->pockets;dst_revision_=s.destination.revision;
            phase_=next;return true;
        }
        if(next==Phase::Reviewed && phase_==Phase::Confirm){
            // Terminal in this build. No receipt, ownership change or deletion.
            phase_=next;return true;
        }
        return false;
    }
};
}
