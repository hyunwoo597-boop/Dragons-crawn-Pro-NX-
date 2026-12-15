#pragma once
// Local inventory coordinates and trade-eligibility checks.
// No wire format or save writer here.
#include <array>
#include <cstdint>
namespace dcp::gift {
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
inline bool can_offer(const Bag& b,int cell){
    if(cell<0 || cell>=10 || !b.pockets.available(cell+1)) return false;
    const auto& row=b.rows[cell];
    return row.kind==dcgift::Kind::Unworn && dcgift::Inspect(row.record.data())==row;
}
// Trade variant: abnormal items (strength outside 0..100) may be
// offered only with a developer signature (allow_abnormal). The
// picking UI passes true so they can be selected; the backend then
// requires the signing key and signs, or rejects with a clear error.
inline bool can_offer_trade(const Bag& b,int cell,bool allow_abnormal){
    if(!can_offer(b,cell))return false;
    return allow_abnormal||!dcgift::AbnormalItem(b.rows[cell].record.data());
}
inline bool offer_mode_trade(const Bag& b,int cell,bool allow_abnormal){
    if(!can_offer_trade(b,cell,allow_abnormal))return false;
    int id=dcgift::load32(b.rows[cell].record.data()+64)&0x1ffffffu;
    return b.character==16||possible(id,b.klass,b.klass);
}
}
