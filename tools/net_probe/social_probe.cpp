// PS4NX: runs the Switch friends panel's client (the PC launcher's OnlineClient over the Mbed TLS WebSocket) against
// a lobby the way the Options menu drives it: open the page, poll every frame, leave, open again. Under ASan/UBSan.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>

#include "net/online_config.h"
#include "net/online_version.h"
#include "online_client.h"

int main(int argc, char** argv) {
    const std::string url = argc > 1 ? argv[1] : "wss://dcp-lobby.saulobenigno.workers.dev";
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "ps4nx_social_probe";
    std::filesystem::create_directories(dir);
    dcp::net::OnlineConfig config;
    config.enabled = true;
    config.lobby = url;
    config.name = "PS4NX_probe";
    dcp::OnlineClient client(dir);
    const auto t0 = std::chrono::steady_clock::now();
    auto now = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() + 1000.0; };
    auto run = [&](bool shown, double seconds) {
        const double end = now() + seconds;
        while (now() < end) {
            client.Update(shown, config, dcp::net::kOnlineGame, now());
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
        const auto& st = client.state();
        std::printf("shown=%d link=%d code=%s friends=%zu in=%zu out=%zu notice=%s\n", shown, int(st.link),
                    st.friend_code.c_str(), st.friends.size(), st.incoming.size(), st.outgoing.size(), st.notice.c_str());
    };
    run(true, 40);   // open the Online page and stay (keepalive, refreshes)
    run(false, 3);   // leave it
    run(true, 15);   // open again
    client.AddFriend("ZZZZ-ZZZZ");
    run(true, 8);
    run(false, 12);  // leave; the stopping link must finish cleanly
    std::printf("done\n");
    return 0;
}
