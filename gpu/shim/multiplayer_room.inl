// The Discord invite as a QR code: merged black runs on a 328px white square.
// No file access or network request.
void DrawQrPanel(const LogShareStatus* transfer, const uint8_t* modules, int n) {
    static constexpr unsigned short ink[][4] = {
        {46,46,103,54}, {119,46,135,54}, {143,46,151,54}, {200,46,208,54}, {224,46,281,54},
        {46,54,54,95}, {95,54,103,95}, {119,54,127,62}, {143,54,168,62}, {176,54,208,62},
        {224,54,232,95}, {273,54,281,95}, {62,62,87,87}, {111,62,143,70}, {151,62,200,70},
        {208,62,216,79}, {240,62,265,87}, {127,70,135,79}, {143,70,151,79}, {192,70,200,87},
        {111,79,135,87}, {168,79,176,87}, {111,87,119,103}, {143,87,184,95}, {192,87,208,95},
        {46,95,103,103}, {127,95,135,103}, {143,95,151,103}, {159,95,168,103}, {176,95,184,103},
        {192,95,200,103}, {208,95,216,103}, {224,95,281,103}, {143,103,159,111}, {168,103,192,111},
        {54,111,62,119}, {79,111,87,119}, {95,111,103,119}, {111,111,127,127}, {135,111,151,119},
        {168,111,176,119}, {192,111,200,127}, {216,111,224,119}, {232,111,248,127}, {257,111,265,119},
        {54,119,87,127}, {135,119,143,127}, {159,119,184,127}, {257,119,281,127}, {46,127,54,135},
        {70,127,79,135}, {95,127,111,135}, {127,127,135,135}, {143,127,168,135}, {216,127,224,135},
        {240,127,265,135}, {273,127,281,135}, {46,135,62,143}, {119,135,143,143}, {168,135,224,143},
        {265,135,281,143}, {54,143,79,151}, {87,143,103,151}, {111,143,127,151}, {168,143,192,151},
        {200,143,216,151}, {232,143,240,151}, {248,143,257,151}, {273,143,281,168}, {54,151,95,159},
        {111,151,119,159}, {151,151,159,159}, {184,151,200,159}, {224,151,232,159}, {240,151,248,168},
        {257,151,265,159}, {46,159,54,168}, {70,159,87,168}, {95,159,103,168}, {111,159,159,168},
        {192,159,200,168}, {216,159,224,168}, {62,168,70,176}, {87,168,95,176}, {103,168,119,176},
        {127,168,135,176}, {143,168,168,176}, {176,168,184,184}, {208,168,216,176}, {232,168,240,176},
        {248,168,257,176}, {62,176,87,184}, {95,176,103,184}, {127,176,151,184}, {159,176,168,192},
        {200,176,208,184}, {216,176,224,184}, {265,176,273,184}, {46,184,70,192}, {87,184,95,192},
        {103,184,111,192}, {184,184,200,192}, {232,184,248,192}, {273,184,281,200}, {62,192,79,200},
        {87,192,111,200}, {143,192,159,200}, {168,192,176,200}, {192,192,200,200}, {208,192,216,200},
        {248,192,265,200}, {62,200,70,208}, {111,200,135,208}, {151,200,159,208}, {168,200,208,208},
        {248,200,257,208}, {265,200,281,216}, {46,208,103,216}, {111,208,119,216}, {127,208,143,216},
        {184,208,192,216}, {200,208,248,216}, {111,216,159,224}, {168,216,176,224}, {200,216,216,232},
        {240,216,248,232}, {257,216,265,224}, {273,216,281,232}, {46,224,103,232}, {127,224,151,232},
        {168,224,192,232}, {224,224,232,232}, {46,232,54,273}, {95,232,103,273}, {127,232,135,240},
        {151,232,159,240}, {168,232,176,240}, {184,232,216,240}, {240,232,257,240}, {265,232,273,240},
        {62,240,87,265}, {111,240,127,248}, {159,240,168,265}, {192,240,248,248}, {265,240,281,248},
        {119,248,151,257}, {176,248,184,265}, {232,248,240,257}, {248,248,273,257}, {119,257,127,265},
        {143,257,151,265}, {200,257,224,265}, {265,257,281,273}, {111,265,127,273}, {135,265,168,273},
        {184,265,192,281}, {208,265,216,273}, {224,265,240,273}, {46,273,103,281}, {127,273,135,281},
        {168,273,176,281}, {208,273,232,281}, {240,273,248,281}, {265,273,273,281},
    };
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float k = std::min(screen.x / 1280.f, screen.y / 720.f);
    if (k <= 0) return;
    auto* dl = ImGui::GetForegroundDrawList();
    auto* font = ImGui::GetFont();
    auto pt = [&](float x, float y) {
        return ImVec2(std::round(screen.x * .5f + x*k), std::round(screen.y * .5f + y*k));
    };
    auto label = [&](float x, float y, float size, ImU32 color, const char* text) {
        const float w = font->CalcTextSizeA(size*k, 100000.f, 0.f, text).x;
        const float fit = w > 464*k ? 464*k/w : 1.f;
        dl->AddText(font, size*k*fit, pt(x-w*fit/(2*k), y), color, text);
    };
    dl->AddRectFilled({0,0}, screen, IM_COL32(5, 3, 10, 185));
    dl->AddRectFilled(pt(-484,-257), pt(484,257), IM_COL32(24, 17, 22, 255), 14*k);
    dl->AddRect(pt(-484,-257), pt(484,257), kMenuGold, 14*k, 0, 2*k);
    dl->AddRect(pt(-476,-249), pt(476,249), kMenuRule, 10*k);
    const bool saves = transfer && transfer->mode == LOG_SHARE_SAVES;
    const bool logs = transfer && transfer->mode == LOG_SHARE_LOGS;
    label(0,-221,35,kMenuGold,transfer ? (logs ? NxUiText("로그 파일 전송","Send log files","ログファイル転送") : saves ? NxUiText("세이브 받기 · 넣기","Save import / export","セーブの入出力") : NxUiText("모드 받기","Receive mods","MODの受信")) : NxUiText("온라인 커뮤니티","Online community","オンラインコミュニティ"));
    dl->AddLine(pt(-425,-156),pt(-12,-156),kMenuRule,2*k);
    dl->AddLine(pt(12,-156),pt(425,-156),kMenuRule,2*k);
    MenuDiamond(dl,pt(0,-156),7*k);
    dl->AddRectFilled(pt(-439,-127),pt(-95,217),IM_COL32(255,255,255,255),6*k);
    if (transfer) {
        const auto& st = *transfer;
        // Use the current server URL, never the community artwork. Leave four
        // unobstructed modules of white space and align every cell to pixels.
        const int cell = int(std::floor(328*k / (n+8)));
        const bool ready = modules && n > 0 && n <= 41 && cell > 0;
        if (ready) {
            const auto center = pt(-267,45);
            const float x0 = center.x - std::floor(n*cell*.5f);
            const float y0 = center.y - std::floor(n*cell*.5f);
            for (int y = 0; y < n; ++y) {
                for (int x = 0; x < n;) {
                    if (!modules[y*n+x]) { ++x; continue; }
                    const int start = x++;
                    while (x < n && modules[y*n+x]) ++x;
                    dl->AddRectFilled({x0+start*cell,y0+y*cell}, {x0+x*cell,y0+(y+1)*cell},
                                      IM_COL32(0,0,0,255));
                }
            }
        } else {
            label(-267,32,20,IM_COL32(34,23,18,255),NxUiText("오른쪽 주소를 입력하세요.","Enter the address on the right.","右のアドレスを入力してください。"));
        }
        label(177,-109,27,kMenuGold,NxUiText("휴대폰 연결","Phone connection","スマートフォン接続"));
        label(177,-61,21,kMenuIvory,ready ? NxUiText("같은 Wi-Fi에서 QR 코드를 스캔하세요.","Scan the QR code on the same Wi-Fi.","同じWi-FiでQRコードを読み取ってください。")
                                          : NxUiText("휴대폰 브라우저에 주소를 입력하세요.","Enter the URL in your phone browser.","スマートフォンのブラウザーにURLを入力してください。"));
        label(177,-27,21,kMenuIvory,logs ? NxUiText("휴대폰에서 로그 파일을 다운로드하세요.","Download log files on your phone.","スマートフォンでログをダウンロードしてください。")
                                           : saves ? NxUiText("휴대폰에서 세이브를 받거나 넣을 수 있습니다.","Import or export saves on your phone.","スマートフォンでセーブを入出力できます。")
                                           : NxUiText("휴대폰에서 설치할 모드 파일을 선택하세요.","Choose mod files on your phone.","スマートフォンでMODファイルを選択してください。"));
        label(177,12,20,kMenuGold,st.url);
        char stats[128];
        if (logs)
            std::snprintf(stats,sizeof(stats),NxUiText("다운로드 %d회    남은 시간 %d:%02d","Downloads %d    Time left %d:%02d","ダウンロード %d回    残り時間 %d:%02d"),
                          st.downloads,st.seconds_left/60,st.seconds_left%60);
        else if (saves)
            std::snprintf(stats,sizeof(stats),NxUiText("받기 %d회    넣기 %d개    남은 시간 %d:%02d","Export %d    Import %d    Time %d:%02d","出力 %d回    入力 %d個    残り %d:%02d"),
                          st.downloads,st.installed,st.seconds_left/60,st.seconds_left%60);
        else
            std::snprintf(stats,sizeof(stats),NxUiText("설치 %d개    남은 시간 %d:%02d","Installed %d    Time left %d:%02d","インストール %d個    残り %d:%02d"),
                          st.installed,st.seconds_left/60,st.seconds_left%60);
        label(177,57,20,kMenuIvory,stats);
        if (logs) {
            std::snprintf(stats,sizeof(stats),NxUiText("로그 파일 %d개","Log files %d","ログファイル %d個"),st.files);
            label(177,97,20,kMenuGold,stats);
        }
        // PS4NX: an upload that reached 100% says so: "installing" while the zip is unpacked, then "done" with the
        // count of files put in this session, until the next upload starts (a new session starts again from 0 installed).
        static unsigned done_generation = st.generation;
        static bool done = false;
        if (st.installed == 0) { done = false; done_generation = st.generation; }
        if (st.generation != done_generation) {
            done_generation = st.generation;
            done = true;
        }
        if (logs) {
        } else if (st.receive_total > 0) {
            done = false;
            const float progress = std::clamp(float(st.receiving)/float(st.receive_total),0.f,1.f);
            if (st.receiving >= st.receive_total)
                std::snprintf(stats,sizeof(stats),"%s",NxUiText("전송 완료 · 설치 중...","Transferred · installing...","転送完了 · インストール中..."));
            else
                std::snprintf(stats,sizeof(stats),NxUiText("전송 중 %d%%","Transferring %d%%","転送中 %d%%"),int(progress*100));
            label(177,97,20,kMenuGold,stats);
            dl->AddRectFilled(pt(-21,132),pt(375,138),kMenuRule);
            if (progress > 0) dl->AddRectFilled(pt(-21,132),pt(-21+396*progress,138),kMenuGold);
        } else if (done) {
            const ImU32 ok = IM_COL32(150,230,140,255);
            std::snprintf(stats,sizeof(stats),
                          saves ? NxUiText("완료! 세이브 파일 %d개를 넣었어요","Done! %d save files imported","完了！セーブ %d個を入れました")
                                : NxUiText("완료! 모드 파일 %d개를 설치했어요","Done! %d mod files installed","完了！MOD %d個をインストールしました"),
                          st.installed);
            label(177,97,22,ok,stats);
            dl->AddRectFilled(pt(-21,132),pt(375,138),ok);
            label(177,146,17,kMenuIvory,NxUiText("게임을 다시 시작하면 적용돼요.","Restart the game to apply.","ゲームを再起動すると反映されます。"));
        } else if (st.last[0]) {
            // Keep long file names from displacing the close hint or the QR.
            const auto lines = WrapLines(st.last,456*k*ImGui::GetFontSize()/(18*k));
            const size_t first = lines.size() > 2 ?
                2*(size_t(ImGui::GetTime()/5.0)%((lines.size()+1)/2)) : 0;
            for (size_t i=first; i<lines.size() && i<first+2; ++i)
                label(177,97+26.f*(i-first),18,kMenuGold,lines[i].c_str());
        }
        label(177,176,21,kMenuIvory,dcp::Tr("A / B: close"));
        return;
    }
    for (const auto& r : ink) {
        dl->AddRectFilled(pt(-431.f+r[0],-119.f+r[1]), pt(-431.f+r[2],-119.f+r[3]),
                          IM_COL32(0,0,0,255));
    }
    label(177,-102,28,kMenuGold,NxUiText("디스코드 서버","Discord server","Discordサーバー"));
    label(177,-39,23,kMenuIvory,NxUiText("스위치용 드래곤즈 크라운 프로에서","Dragon's Crown Pro for Switch","Switch版ドラゴンズクラウン・プロ"));
    label(177,-3,23,kMenuIvory,NxUiText("함께할 동료를 찾고 공략을 나눠 보세요.","Find companions and share tips.","仲間を見つけ、攻略情報を共有しましょう。"));
    label(177,67,22,kMenuIvory,NxUiText("휴대폰 카메라로 QR 코드를 스캔하세요.","Scan the QR code with your phone.","スマートフォンでQRコードを読み取ってください。"));
    label(177,105,19,kMenuGold,"discord.gg/p5gKGcvuP");
    label(177,176,21,kMenuIvory,dcp::Tr("A / B: close"));
}

void DrawMultiplayerRoom() {
    DrawQrPanel(nullptr, nullptr, 0);
}
