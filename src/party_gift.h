#pragma once
#include "net/json.h"
#include "net/peer_socket.h"
namespace dcp::online {
net::Json gift_sync(net::Json action={});
net::Json party_step(std::shared_ptr<net::PeerSocket>,uint64_t,uint64_t,uint64_t,const std::string&,const net::Json&);
}
