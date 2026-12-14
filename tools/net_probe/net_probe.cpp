// PS4NX: checks the network library's Mbed TLS build against a lobby with nothing signed in: TLS handshake with the
// built-in roots, WebSocket upgrade, then one call that needs no account (an answer of any kind proves the round trip).
#include <cstdio>
#include <string>

#include "net/json.h"
#include "net/lobby_link.h"

int main(int argc, char** argv) {
    const std::string url = argc > 1 ? argv[1] : "wss://dcp-lobby.saulobenigno.workers.dev";
    dcp::net::LobbySession session;
    std::string error;
    if (!session.connect(url, &error, 15000)) {
        std::printf("FAIL connect %s: %s\n", url.c_str(), error.c_str());
        return 1;
    }
    std::printf("OK TLS + WebSocket: %s\n", url.c_str());
    dcp::net::Json body = dcp::net::Json::Object();
    body.set("id", "ps4nx-probe-0000");
    std::string code;
    const auto reply = session.call("incident.status", std::move(body), &code);
    if (reply) {
        std::printf("OK lobby answered: %s\n", reply->dump().c_str());
    } else if (code != "timeout" && !code.empty()) {
        std::printf("OK lobby answered with code: %s\n", code.c_str());
    } else {
        std::printf("FAIL no answer (%s)\n", code.c_str());
        return 2;
    }
    session.close();
    return 0;
}
