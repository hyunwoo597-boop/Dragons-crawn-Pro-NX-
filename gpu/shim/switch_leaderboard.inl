// Switch-only, explicitly opt-in, unverified local boss time sharing.
// No dependency on the existing multiplayer lobby or its identity.
struct SwitchBoardRow { std::string name; uint32_t ms; int klass; std::vector<int> trophies; };
struct SwitchBoardData {
    std::mutex mutex;
    bool busy = false;
    int board = -1;
    std::vector<SwitchBoardRow> rows;
    std::string status;
};
SwitchBoardData& SwitchBoard() { static auto* data = new SwitchBoardData; return *data; }
bool switch_board_open = false;
int switch_board_index = 0;
int switch_board_confirm = 0;
int board_category = 0;
int trophy_player=0, trophy_page=0;
int switch_board_rank_page=0;
constexpr int kLargeRankPageSize=3;
// Display limit only: the service retains every registered record.
constexpr int kBoardRankLimit=10;
constexpr int kTrophyPageSize=6;
const char* const boss_names[] = {"하피","와이번","둠 비틀","골렘","게이저","해적","미노타우로스","뱀파이어","워록","메두사","레이스","킬러 래빗","크라켄","사이클롭스","키마이라","가고일 게이트","레드 드래곤","아크 데몬","에이션트 드래곤","데몬 로드","20보스 연속전"};
static_assert(sizeof(boss_names)/sizeof(*boss_names) == BOSS_BATTLE_ENCOUNTERS+1);
std::map<std::string,uint32_t> my_board_times;
bool board_participating() {
    const char* value = std::getenv("DCP_LEADERBOARD_PARTICIPATE");
    return value && !std::strcmp(value,"1");
}
std::chrono::steady_clock::time_point switch_board_confirm_until;
const char* SwitchBoardId(int index) {
    static const char* const extra[] = {"@character","@combat","@trophy"};
    if (index > BOSS_BATTLE_ENCOUNTERS && index <= BOSS_BATTLE_ENCOUNTERS+3) return extra[index-BOSS_BATTLE_ENCOUNTERS-1];
    if (index == BOSS_BATTLE_ENCOUNTERS) return "@fight_all";
    const auto* b = boss_battle_encounter(index);
    return b ? b->id : "";
}
int BoardClass(const std::string& key) {
    const auto sep = key.rfind('|');
    if (sep == std::string::npos) return -1;
    static constexpr const char* names[] = {"Fighter","Amazon","Elf","Dwarf","Sorceress","Wizard"};
    for (int i=0;i<6;++i) if (key.compare(sep+1,std::string::npos,names[i])==0) return i;
    return -1;
}

ImTextureData* BoardPortrait(int klass) {
    if (klass<0 || klass>=6) return nullptr;
    struct Cache {
        std::mutex lock;
        std::map<dcp::CharacterClass,dcp::SpriteImage> images;
        ImTextureData* textures[6]{};
    };
    static Cache cache;
    static const bool started=[] {
        try { dcp::net::run_detached([] {
            try {
                const auto root=std::filesystem::path(nx_platform_game_dir());
                std::vector<std::unique_ptr<dcp::CpkArchive>> archives;
                for(const char* file:{"DRACRO_PATCH_JP.CPK","DRACRO_CK.CPK","DRACRO.CPK"}) {
                    auto archive=std::make_unique<dcp::CpkArchive>();
                    if(archive->Open(root/file)) archives.push_back(std::move(archive));
                }
                auto read=[&](const char* entry) {
                    for(const auto& archive:archives) if(const auto* found=archive->Find(entry)) {
                        auto data=archive->Read(*found);
                        if(!data.empty()) return data;
                    }
                    return std::vector<uint8_t>{};
                };
                std::map<dcp::CharacterClass,dcp::SpriteImage> images;
                std::string error;
                dcp::LoadClassPortraits(read,images,error);
                std::lock_guard<std::mutex> guard(cache.lock);
                cache.images=std::move(images);
            } catch (...) {}
        }); } catch (...) {}
        return true;
    }();
    (void)started;
    auto*& tex=cache.textures[klass];
    if(tex) return tex;
    std::lock_guard<std::mutex> guard(cache.lock);
    auto it=cache.images.find(static_cast<dcp::CharacterClass>(klass));
    if(it==cache.images.end()) return nullptr;
    const auto& face=it->second;
    if(face.width>0 && face.height>0 && face.rgba.size()==size_t(face.width)*face.height*4) {
        tex=IM_NEW(ImTextureData)();
        tex->Create(ImTextureFormat_RGBA32,face.width,face.height);
        std::memcpy(tex->GetPixels(),face.rgba.data(),face.rgba.size());
        ImGui::RegisterUserTexture(tex);
    }
    cache.images.erase(it);
    return tex;
}
dcp::net::Json SwitchBoardSnapshot() {
    using dcp::net::Json;
    const size_t n = boss_battle_record_format(nullptr, 0);
    if (n > 256 * 1024) throw std::runtime_error("record too large");
    std::vector<char> buffer(n + 1);
    if (boss_battle_record_format(buffer.data(), buffer.size()) != n) throw std::runtime_error("record changed");
    std::istringstream input(buffer.data());
    std::string line;
    if (!std::getline(input, line) || line != "DCP Boss Battle 3") throw std::runtime_error("record format");
    std::map<std::string, uint32_t> best;
    std::map<std::string,int> owners;
    uint64_t total_wins = 0;
    std::map<std::string,unsigned> cleared_by_character;
    while (std::getline(input, line)) {
        std::istringstream cells(line);
        std::vector<std::string> fields;
        for (std::string cell; std::getline(cells, cell, '\t');) fields.push_back(cell);
        if (fields.size() < 2) continue;
        const bool all = fields[1] == "@fight_all";
        if (fields.size() != (all ? 8u : 7u)) continue;
        bool known = all;
        for (int i = 0; i < BOSS_BATTLE_ENCOUNTERS; ++i)
            if (fields[1] == SwitchBoardId(i)) known = true;
        if (!known) continue;
        const unsigned long wins = std::stoul(fields[3]), ms = std::stoul(fields.back());
        if (wins && !all) {
            total_wins += wins;
            ++cleared_by_character[fields[0]];
        }
        if (!wins || ms < 1000 || ms > 86400000) continue;
        auto& old = best[fields[1]];
        if (!old || ms < old) { old = uint32_t(ms); owners[fields[1]]=BoardClass(fields[0]); }
    }
    Json entries = Json::Array();
    for (const auto& [boss, ms] : best) {
        Json e = Json::Object(); e.set("board", boss); e.set("ms", ms); if(owners[boss]>=0) e.set("klass",owners[boss]); entries.push(std::move(e));
    }
    unsigned distinct = 0;
    int distinct_class=-1;
    for (const auto& character : cleared_by_character) if(character.second>distinct) { distinct=character.second; distinct_class=BoardClass(character.first); }
    auto score = [&](const char* board, uint32_t value) {
        if (!value) return;
        Json entry=Json::Object(); entry.set("board",board); entry.set("score",value); if(!std::strcmp(board,"@character") && distinct_class>=0) entry.set("klass",distinct_class); entries.push(std::move(entry));
    };
    score("@character",distinct);
    score("@combat",uint32_t(std::min<uint64_t>(total_wins,2147483647)));
    uint8_t ids[128];
    const auto count=trophy_runtime_board_ids(ids);
    if(count) {
        Json earned=Json::Array();
        for(unsigned i=0;i<count;++i) earned.push(int(ids[i]));
        Json entry=Json::Object();
        entry.set("board","@trophy"); entry.set("score",count); entry.set("earned",std::move(earned));
        entries.push(std::move(entry));
    }
    return entries;
}
// PS4NX: what was last sent, so a ranking opened after a new record sends it by itself (one publish carries every
// board). The thread that sent it leaves the value here; the menu saves it to nx.ini (setenv is not thread safe).
std::atomic<uint64_t> switch_board_sent_pending{0};
bool switch_board_report = false;
uint64_t SwitchBoardHash(const dcp::net::Json& entries) {
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : entries.dump()) h = (h ^ c) * 1099511628211ULL;
    return h ? h : 1;
}
std::string SavedBoardName() {
    const char* name = std::getenv("DCP_LEADERBOARD_NAME");
    return name && *name ? std::string(name) : std::string();
}
bool SwitchBoardChanged() {
    try {
        const auto entries = SwitchBoardSnapshot();
        if (!entries.size()) return false;
        const char* sent = std::getenv("DCP_LEADERBOARD_SENT");
        return !sent || std::strtoull(sent, nullptr, 16) != SwitchBoardHash(entries);
    } catch (...) { return false; }
}
void RequestSwitchBoard(const char* action, std::string name = {}, bool then_list = false) {
    using namespace dcp::net;
    const std::string op(action);
    // Fixed, independently deployed WSS service. No nx.ini configuration required.
    // Do not forward this installation's ranking identity to an arbitrary override host.
    const std::string url = "wss://dqp-nx-leaderboard-beta.hyunwookim-823.workers.dev/leaderboard";
    const int index = switch_board_index;
    const std::string board = SwitchBoardId(index);
    const std::filesystem::path identity_dir = std::filesystem::path(nx_platform_root()) / "leaderboard";
    auto& d = SwitchBoard();
    {
        std::lock_guard<std::mutex> lock(d.mutex);
        if (d.busy) return;
        d.rows.clear(); d.board = index;
        d.busy = true; d.status = "서버 연결 중...";
    }
    try {
        run_detached([url, op, name, index, board, identity_dir, then_list] {
            std::vector<SwitchBoardRow> rows;
            std::string status = "서버 연결 실패";
            try {
                Json body = Json::Object();
                body.set("board", board); body.set("edition", "dqp-nx-beta-1");
                uint64_t sent_hash = 0;
                bool ready = true;
                if (op != "list") {
                    const auto id = load_identity(identity_dir, op == "publish");
                    if (!id.ok()) { status = "전용 계정 없음 / 읽기 실패"; ready = false; }
                    else {
                        body.set("account", u64_text(id.account)); body.set("secret", id.secret);
                        if (op == "publish") {
                            body.set("name", online_name(name));
                            auto entries = SwitchBoardSnapshot();
                            if (!entries.size()) { status = "등록할 기록 없음"; ready = false; }
                            sent_hash = SwitchBoardHash(entries);
                            body.set("entries", std::move(entries));
                        }
                    }
                }
                LobbySession session;
                std::string error, code;
                if (ready && session.connect(url, &error, 5000)) {
                    auto answer = session.call(op, std::move(body), &code);
                    if (answer && op == "publish") switch_board_sent_pending = sent_hash;
                    // An automatic publish (a ranking opened after a new record) then shows the board that was opened.
                    if (answer && then_list) {
                        Json list = Json::Object();
                        list.set("board", board); list.set("edition", "dqp-nx-beta-1");
                        answer = session.call("list", std::move(list), &code);
                    }
                    if (answer) {
                        for (const auto& item : (*answer)["rows"].items()) {
                            const auto& n = item["name"].as_string();
                            const auto ms = item[index > BOSS_BATTLE_ENCOUNTERS ? "score" : "ms"].as_int();
                            if (rows.size() < size_t(kBoardRankLimit) && !n.empty() && n.size() <= 16 && (index > BOSS_BATTLE_ENCOUNTERS ? ms > 0 && ms <= 2147483647 : ms >= 1000 && ms <= 86400000))
                                {
                                SwitchBoardRow row{n,uint32_t(ms),int(item["klass"].as_int(-1)),{}};
                                for(const auto& earned:item["earned"].items()){
                                    const auto id=earned.as_int(-1);
                                    if(id>=0 && id<128 && row.trophies.size()<128) row.trophies.push_back(int(id));
                                }
                                rows.push_back(std::move(row));
                            }
                        }
                        status = then_list ? "새 기록 자동 등록 완료" : op == "publish" ? "기록 등록 완료" : op == "remove" ? "공개 기록 삭제 완료" :
                                 rows.empty() ? "등록된 기록 없음" : "조회 완료";
                    } else status = code == "record_cooldown" ? "등록한 기록을 변경하려면 직전 등록 후 30초가 지나야 합니다." :
                                    code == "network_cooldown" ? "같은 네트워크에서 방금 등록했습니다. 2초 후 다시 시도하세요." :
                                    code == "board_full" ? "순위표의 신규 등록 정원이 찼습니다." :
                                    code == "unauthorized" ? "이 기기의 순위표 계정을 인증할 수 없습니다." :
                                    code == "limit" ? "요청 제한: 잠시 후 다시 시도" : "서버 요청 실패";
                }
            } catch (...) { status = "기록 또는 통신 처리 실패"; }
            auto& d = SwitchBoard();
            std::lock_guard<std::mutex> lock(d.mutex);
            d.rows = std::move(rows); d.status = std::move(status); d.board = index; d.busy = false;
        });
    } catch (...) {
        std::lock_guard<std::mutex> lock(d.mutex); d.busy = false; d.status = "작업 시작 실패";
    }
}
void OpenSwitchLeaderboard(int category) {
    if (category==6) {
        // PS4NX: one press registers every record at once (boss times, 20 bosses, characters, wins, trophies) and joins
        // the rankings; the name is asked only the first time. Y twice in a ranking deletes the records and leaves.
        if (!board_participating() && !nx_platform_save_ini("LEADERBOARD_PARTICIPATE","1")) { state.status = "Could not save nx.ini."; return; }
        state.status.clear();
        {
            auto& data=SwitchBoard();
            std::lock_guard<std::mutex> lock(data.mutex);
            if (data.busy) { state.status="순위표 서버와 통신 중입니다. 잠시 후 다시 눌러 주세요."; return; }
        }
        std::string name = SavedBoardName();
        if (name.empty()) {
            char typed[32] = {};
            if (nx_platform_keyboard("SwitchPlayer", "공개 순위 이름 (영문/숫자)", 16, typed, sizeof(typed)) != 1 || !typed[0]) {
                state.status = "이름을 정하지 않아 등록하지 않았어요.";
                return;
            }
            name = dcp::net::online_name(typed);
            nx_platform_save_ini("LEADERBOARD_NAME", name.c_str());
        }
        switch_board_index = 0;
        RequestSwitchBoard("publish", name);
        switch_board_report = true;
        state.status = "순위표에 내 기록 전체를 등록하는 중...";
        return;
    }
    {
        auto& data=SwitchBoard();
        std::lock_guard<std::mutex> lock(data.mutex);
        if (data.busy) { state.status="순위표를 불러오는 중입니다. 잠시 후 다시 선택하세요."; return; }
    }
    state.status.clear();
    switch_board_open = true;
    switch_board_confirm = 0;
    board_category = category;
    trophy_player=trophy_page=0;
    switch_board_rank_page=0;
    switch_board_index=board_category>=1 && board_category<=4 ? BOSS_BATTLE_ENCOUNTERS+board_category-1 : 0;
    if (board_category<=4) {
        const std::string name = SavedBoardName();
        if (board_participating() && !name.empty() && SwitchBoardChanged()) RequestSwitchBoard("publish", name, true);
        else RequestSwitchBoard("list");
    }
    if (board_category==5) {
        my_board_times.clear();
        try {
            const auto snapshot=SwitchBoardSnapshot();
            for (const auto& item:snapshot.items()) {
                const auto& id=item["board"].as_string();
                my_board_times[id]=uint32_t(item[id=="@character" || id=="@combat" || id=="@trophy" ? "score" : "ms"].as_int());
            }
        } catch (...) {}
    }
}
void ResetSwitchLeaderboard() { switch_board_open = false; switch_board_confirm = 0; }
bool HandleSwitchLeaderboard() {
    if (const uint64_t sent = switch_board_sent_pending.exchange(0)) {
        char text[24];
        std::snprintf(text, sizeof text, "%016llx", (unsigned long long)sent);
        nx_platform_save_ini("LEADERBOARD_SENT", text);
    }
    if (switch_board_report) { // the result of the registration started by turning participation on
        auto& d = SwitchBoard();
        std::lock_guard<std::mutex> lock(d.mutex);
        if (!d.busy) { switch_board_report = false; state.status = d.status == "기록 등록 완료" ? "순위표에 내 기록 전체를 등록했어요." : d.status; }
    }
    if (!switch_board_open) return false;
    const auto press = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
    if (press(ImGuiKey_GamepadFaceRight) || press(ImGuiKey_Escape)) { ResetSwitchLeaderboard(); return true; }
    if (std::chrono::steady_clock::now() > switch_board_confirm_until) switch_board_confirm = 0;
    bool busy; { auto& d = SwitchBoard(); std::lock_guard<std::mutex> lock(d.mutex); busy = d.busy; }
    if (busy) return true;
    int dir = press(ImGuiKey_GamepadDpadLeft) || press(ImGuiKey_LeftArrow) ? -1 :
              press(ImGuiKey_GamepadDpadRight) || press(ImGuiKey_RightArrow) ? 1 : 0;
    if(board_category==4) {
        auto& data=SwitchBoard(); std::lock_guard<std::mutex> lock(data.mutex);
        if(!data.rows.empty() && data.board==switch_board_index){
            const int last=std::min(int(data.rows.size()),kBoardRankLimit)-1;
            int step=int(press(ImGuiKey_GamepadDpadDown)||press(ImGuiKey_DownArrow))-int(press(ImGuiKey_GamepadDpadUp)||press(ImGuiKey_UpArrow));
            trophy_player=std::clamp(trophy_player+step,0,last);
            const int pages=std::max(1,(int(data.rows[trophy_player].trophies.size())+kTrophyPageSize-1)/kTrophyPageSize);
            trophy_page=step?0:std::clamp(trophy_page+dir,0,pages-1);
        }
    }
    if (board_category==5) {
        switch_board_index=(switch_board_index+dir+BOSS_BATTLE_ENCOUNTERS+4)%(BOSS_BATTLE_ENCOUNTERS+4);
        return true;
    }
    if (board_category>=0 && board_category<=3) {
        const int step=int(press(ImGuiKey_GamepadDpadDown)||press(ImGuiKey_DownArrow))-int(press(ImGuiKey_GamepadDpadUp)||press(ImGuiKey_UpArrow));
        if (step) {
            auto& data=SwitchBoard(); std::lock_guard<std::mutex> lock(data.mutex);
            const int count=data.board==switch_board_index ? std::min(int(data.rows.size()),kBoardRankLimit) : 0;
            const int pages=std::max(1,(count+kLargeRankPageSize-1)/kLargeRankPageSize);
            switch_board_rank_page=std::clamp(switch_board_rank_page+step,0,pages-1);
            return true;
        }
    }
    if (dir && board_category==0) { switch_board_rank_page=0; switch_board_index = (switch_board_index + dir + BOSS_BATTLE_ENCOUNTERS) % BOSS_BATTLE_ENCOUNTERS; switch_board_confirm = 0; RequestSwitchBoard("list"); }
    else if (press(ImGuiKey_GamepadFaceDown) || press(ImGuiKey_Enter)) { switch_board_confirm = 0; RequestSwitchBoard("list"); }
    else if (board_participating() && press(ImGuiKey_GamepadFaceLeft)) {
        if (switch_board_confirm == 1) {
            switch_board_confirm = 0;
            // PS4NX: the name is asked once; later registrations use it (+ changes it).
            const std::string saved = SavedBoardName();
            if (!saved.empty()) RequestSwitchBoard("publish", saved);
            else {
                char name[32] = {};
                if (nx_platform_keyboard("SwitchPlayer", "공개 순위 이름 (영문/숫자)", 16, name, sizeof(name)) == 1 && name[0]) {
                    auto normalized = dcp::net::online_name(name);
                    nx_platform_save_ini("LEADERBOARD_NAME", normalized.c_str());
                    RequestSwitchBoard("publish", normalized);
                }
            }
        } else { switch_board_confirm = 1; switch_board_confirm_until = std::chrono::steady_clock::now() + std::chrono::seconds(6); }
    } else if (board_participating() && press(ImGuiKey_GamepadStart)) {
        switch_board_confirm = 0;
        char name[32] = {};
        const std::string saved = SavedBoardName();
        if (nx_platform_keyboard(saved.empty() ? "SwitchPlayer" : saved.c_str(), "공개 순위 이름 (영문/숫자)", 16, name, sizeof(name)) == 1 && name[0]) {
            auto normalized = dcp::net::online_name(name);
            nx_platform_save_ini("LEADERBOARD_NAME", normalized.c_str());
            RequestSwitchBoard("publish", normalized);
        }
    } else if (press(ImGuiKey_GamepadFaceUp)) {
        if (switch_board_confirm == 2) { switch_board_confirm = 0; nx_platform_save_ini("LEADERBOARD_PARTICIPATE","0"); RequestSwitchBoard("remove"); }
        else { switch_board_confirm = 2; switch_board_confirm_until = std::chrono::steady_clock::now() + std::chrono::seconds(6); }
    }
    return true;
}
// Dragon's Crown (NPWR03852_00), shared PS3/PS4/Vita trophy list.
// Display-only: original game XML can be encrypted/unavailable, while the
// icons and earned ID records are still readable. Never change local unlocks.
// Korean names: https://www.exophase.com/game/dragons-crown-psn/trophies/kr/
// ID ordering and grades: https://psntrophyleaders.com/game/view/dragons-crown-ps4-ps3-psvita
// ID examples cross-checked with Platseekers' per-trophy Trophy ID fields.
// Grade: 1 platinum, 2 gold, 3 silver, 4 bronze.
struct BoardTrophyEntry { const char* name; int grade; };
static constexpr BoardTrophyEntry kBoardTrophies[] = {
    {"드래곤즈 크라운", 1}, // 0
    {"첫 임무", 4}, // 1
    {"도둑맞은 왕홀", 4}, // 2
    {"루카인의 뼈", 4}, // 3
    {"지하 요새 정탐", 4}, // 4
    {"마을 처녀의 실종", 4}, // 5
    {"사라진 보주", 4}, // 6
    {"성역의 정화", 4}, // 7
    {"룬 스톤", 4}, // 8
    {"고대 드래곤의 연구 기록", 4}, // 9
    {"탤리즈먼", 4}, // 10
    {"모든 탤리즈먼", 4}, // 11
    {"파이터 엔딩", 4}, // 12
    {"아마존 엔딩", 4}, // 13
    {"드워프 엔딩", 4}, // 14
    {"엘프 엔딩", 4}, // 15
    {"위저드 엔딩", 4}, // 16
    {"소서리스 엔딩", 4}, // 17
    {"하드 클리어", 3}, // 18
    {"인페르노 클리어", 2}, // 19
    {"세계의 패자", 4}, // 20
    {"역전의 용사", 3}, // 21
    {"전설의 영웅", 3}, // 22
    {"혼돈을 정벌하는 자", 2}, // 23
    {"거리의 무법자", 4}, // 24
    {"통큰 쇼핑", 4}, // 25
    {"방어의 달인", 4}, // 26
    {"거침없는 탐구자", 4}, // 27
    {"생명의 은인", 4}, // 28
    {"자비로운 묘굴인", 4}, // 29
    {"경건한 신도", 4}, // 30
    {"투기장의 위인", 4}, // 31
    {"초일류 요리사", 4}, // 32
    {"미식가", 3}, // 33
    {"높은 곳에 올라선 자", 3}, // 34
    {"위협적인 일격", 3}, // 35
    {"모험가의 경지", 3}, // 36
    {"초보 수집가", 4}, // 37
    {"견습 수집가", 4}, // 38
    {"아마추어 수집가", 4}, // 39
    {"예술 애호가", 4}, // 40
    {"삼류 수집가", 4}, // 41
    {"예술 수집가", 4}, // 42
    {"아트 헌터", 4}, // 43
    {"이류 수집가", 4}, // 44
    {"골수 수집가", 4}, // 45
    {"아트 마니아", 4}, // 46
    {"일류 수집가", 4}, // 47
    {"갤러리 오너", 2}, // 48
};
static constexpr unsigned kBoardTrophyCount=sizeof(kBoardTrophies)/sizeof(kBoardTrophies[0]);
static constexpr unsigned BoardTrophyGradeCount(int grade) {
    unsigned count=0;
    for(const auto& entry:kBoardTrophies) if(entry.grade==grade) ++count;
    return count;
}
static_assert(kBoardTrophyCount==49 && BoardTrophyGradeCount(1)==1 &&
    BoardTrophyGradeCount(2)==3 && BoardTrophyGradeCount(3)==7 && BoardTrophyGradeCount(4)==38);
static constexpr const BoardTrophyEntry* BoardTrophyById(int id) {
    return id>=0 && unsigned(id)<kBoardTrophyCount ? &kBoardTrophies[id] : nullptr;
}
static_assert(BoardTrophyById(2)->grade==4 && BoardTrophyById(10)->grade==4 &&
    BoardTrophyById(48)->grade==2 && BoardTrophyById(-1)==nullptr && BoardTrophyById(49)==nullptr);

ImTextureData* BoardTrophyIcon(int id) {
    static std::map<int,ImTextureData*> cached;
    if(auto it=cached.find(id);it!=cached.end()) return it->second;
    char path[512];
    if(!trophy_runtime_board_icon(id,path,sizeof(path))) return nullptr;
    auto*& tex=cached[id];
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    const auto bytes=file.tellg();
    if(bytes<=0 || bytes>2*1024*1024) return nullptr;
    std::vector<unsigned char> png(static_cast<size_t>(bytes));
    file.seekg(0);
    if(!file.read(reinterpret_cast<char*>(png.data()),bytes)) return nullptr;
    DcpPng::Image img;
    if(!DcpPng::DecodeRgba(png.data(),png.size(),img) || img.width<=0 || img.height<=0) return nullptr;
    const float scale=std::min(1.f,96.f/std::max(img.width,img.height));
    const int w=std::max(1,int(img.width*scale)), h=std::max(1,int(img.height*scale));
    tex=IM_NEW(ImTextureData)(); tex->Create(ImTextureFormat_RGBA32,w,h);
    auto* dst=static_cast<unsigned char*>(tex->GetPixels());
    for(int y=0;y<h;++y) for(int x=0;x<w;++x)
        std::memcpy(dst+4*(y*w+x),img.rgba.data()+4*((y*img.height/h)*img.width+x*img.width/w),4);
    ImGui::RegisterUserTexture(tex);
    return tex;
}

void DrawBoardIcon(ImDrawList* draw, int i, float cx, float cy, float em) {
    const ImU32 gold = kMenuGold;
    const float r = em*.62f;
    auto p=[&](float a,float b){return ImVec2(cx+a*r,cy+b*r);};
    auto line=[&](float a,float b,float c,float d){draw->AddLine(p(a,b),p(c,d),gold,em*.11f);};
    if(i==0){for(float side:{-1.f,1.f}){line(-side*.8f,.85f,side*.78f,-.8f);line(-side*.82f,.2f,-side*.25f,.76f);}}
    if(i==1){draw->AddBezierCubic(p(-.56f,-.64f),p(-.55f,.64f),p(.55f,.64f),p(.56f,-.64f),gold,em*.12f);line(-.56f,-.64f,.56f,-.64f);line(0,.35f,0,.8f);line(-.48f,.8f,.48f,.8f);for(float side:{-1.f,1.f})draw->AddBezierCubic(p(side*.55f,-.5f),p(side*1.16f,-.7f),p(side*.98f,.22f),p(side*.42f,.12f),gold,em*.09f);}
    if(i==2){DrawMenuIcon(draw,MenuIcon::Person,p(-.3f,0),r*.80f);DrawMenuIcon(draw,MenuIcon::Person,p(.55f,.16f),r*.55f);}
    if(i==3){draw->AddBezierCubic(p(0,-.95f),p(1.75f,.85f),p(-1.1f,1.55f),p(-.7f,-.18f),gold,em*.12f);draw->AddBezierCubic(p(-.7f,-.18f),p(-.25f,.45f),p(.25f,-.35f),p(0,-.95f),gold,em*.12f);}
    if(i==4){draw->AddCircle(p(0,.45f),r*.45f,gold,18,em*.11f);line(-.22f,.04f,-.8f,-.82f);line(.22f,.04f,.8f,-.82f);line(-.8f,-.82f,.8f,-.82f);}
    if(i==5){for(int j=0;j<3;++j)draw->AddRectFilled(p(-.8f+j*.6f,.05f-j*.37f),p(-.4f+j*.6f,.8f),gold,1);}
    if(i==6)DrawMenuIcon(draw,MenuIcon::Globe,p(0,0),r);
}
// Large-print ranking list; all ten ranks remain reachable by up/down.
void DrawLargeSwitchRankList(float em) {
    // Same panel and text sizes as the Trophy rankings screen (DrawSwitchLeaderboard).
    auto* draw=ImGui::GetForegroundDrawList();
    const ImVec2 screen=ImGui::GetIO().DisplaySize;
    const float W=screen.x,H=screen.y;
    if(W<=0||H<=0)return;
    const float left=W*.15f,right=W*.85f;
    const ImU32 gold=IM_COL32(224,191,125,255),ivory=IM_COL32(241,230,210,255);
    auto* font=ImGui::GetFont();
    const auto fitted=[&](const char* text,float desired,float width) {
        const float w=font->CalcTextSizeA(desired,FLT_MAX,0.f,text).x;
        return w>width&&w>0.f?desired*width/w:desired;
    };
    const auto centered=[&](float y,float size,ImU32 col,const char* txt) {
        const float fs=fitted(txt,size,right-left-em*2);
        const float width=font->CalcTextSizeA(fs,FLT_MAX,0.f,txt).x;
        draw->AddText(font,fs,ImVec2((W-width)*.5f,y+(size-fs)*.5f),col,txt);
    };
    draw->AddRectFilled({0,0},screen,IM_COL32(10,8,12,252));
    draw->AddRectFilled({left,H*.05f},{right,H*.95f},IM_COL32(30,24,22,255),5);
    draw->AddRect({left,H*.05f},{right,H*.95f},gold,5.0f,2.0f,ImDrawFlags_None);
    centered(H*.075f,em*1.7f,gold,"온라인 순위표");
    centered(H*.13f,em*1.05f,ivory,"1위부터 10위까지 표시됩니다 · 스위치 전용");
    const char* metrics[]={"캐릭터 순위 · 한 캐릭터로 처치한 보스 종류","전투 기록 순위 · 보스 배틀 누적 승리"};
    const std::string board=board_category>=2?metrics[board_category-2]:board_category==1?boss_names[switch_board_index]:std::string("<  ")+boss_names[switch_board_index]+"  >";
    centered(H*.18f,em*1.3f,gold,board.c_str());
    std::vector<SwitchBoardRow> rows; std::string status;
    {auto& d=SwitchBoard();std::lock_guard<std::mutex> lock(d.mutex);
     if(d.board==switch_board_index){rows=d.rows;status=d.status;}else status="A 버튼으로 새로고침";}
    if(rows.size()>size_t(kBoardRankLimit))rows.resize(kBoardRankLimit);
    const int pages=std::max(1,(int(rows.size())+kLargeRankPageSize-1)/kLargeRankPageSize);
    switch_board_rank_page=std::clamp(switch_board_rank_page,0,pages-1);
    const int first=switch_board_rank_page*kLargeRankPageSize;
    const int end=std::min(int(rows.size()),first+kLargeRankPageSize);
    const float line=H*.165f,gap=H*.012f,rowHeight=line-gap;
    const float x=left+em,edge=right-em,span=edge-x;
    const float rankSize=em*1.50f,nameSize=em*1.60f,recordSize=em*1.60f;
    for(int i=first;i<end;++i) {
        const auto& row=rows[size_t(i)];
        const float y=H*.245f+(i-first)*line,cy=y+rowHeight*.5f;
        const ImU32 color=i==0?IM_COL32(246,206,105,255):i==1?IM_COL32(200,211,226,255):i==2?IM_COL32(209,149,99,255):gold;
        draw->AddRectFilled({x,y},{edge,y+rowHeight},i%2==0?IM_COL32(60,47,34,255):IM_COL32(40,32,28,255),em*.25f);
        if(i<3)draw->AddRectFilled({x,y+gap*.5f},{x+em*.20f,y+rowHeight-gap*.5f},color);
        char rank[16],record[32];
        std::snprintf(rank,sizeof(rank),"%02u",unsigned(i+1));
        if(board_category>=2)std::snprintf(record,sizeof(record),"%u%s",row.ms,board_category==3?"승":"종");
        else std::snprintf(record,sizeof(record),"%u:%02u.%03u",row.ms/60000,(row.ms/1000)%60,row.ms%1000);
        draw->AddText(font,rankSize,{x+em*.80f,cy-rankSize*.5f},color,rank);
        const float side=std::min(rowHeight*.80f,em*3.2f),cx=x+em*4.3f;
        if(auto* face=BoardPortrait(row.klass)){
            const float fit=side/float(std::max(face->Width,face->Height));
            const float fw=face->Width*fit,fh=face->Height*fit;
            draw->AddImage(face->GetTexRef(),{cx-fw*.5f,cy-fh*.5f},{cx+fw*.5f,cy+fh*.5f});
        }
        const float tw=font->CalcTextSizeA(recordSize,FLT_MAX,0.f,record).x;
        const float tx=edge-em*.8f-tw,nx=cx+side*.5f+em*.8f;
        const float ns=fitted(row.name.c_str(),nameSize,std::max(1.f,tx-nx-em));
        const ImVec4 clip(nx,y,tx-em*.45f,y+rowHeight);
        draw->AddText(font,ns,{nx,cy-ns*.5f},ivory,row.name.c_str(),nullptr,0,&clip);
        draw->AddText(font,recordSize,{tx,cy-recordSize*.5f},color,record);
    }
    if(switch_board_confirm==1)status="X 다시 누르면 이름·보스 시간·처치 종수·승리·획득 트로피 목록 공개 (+ 버튼: 이름 바꾸기)";
    if(switch_board_confirm==2)status="Y 다시 누르면 서버 공개 기록 삭제 · 등록 중지";
    if(rows.empty()&&status.empty())status="등록된 기록 없음";
    const std::string nav="상하  순위 페이지  "+std::to_string(switch_board_rank_page+1)+"/"+std::to_string(pages);
    centered(H*.775f,em,ivory,nav.c_str());
    centered(H*.835f,em,gold,status.c_str());
    const char* keys[]={"A","X","Y","B"};
    const char* captions[]={"새로고침","기록 등록","기록 삭제","닫기"};
    for(int i=0;i<4;++i){
        if(i==1&&!board_participating())continue;
        const float bx=left+(right-left)*(.05f+.24f*i),by=H*.91f;
        const float r=em*.58f;
        draw->AddCircleFilled({bx+r,by},r,IM_COL32(50,37,23,255));
        draw->AddCircle({bx+r,by},r,gold,20,1.3f);
        const float kw=font->CalcTextSizeA(em,FLT_MAX,0.f,keys[i]).x;
        draw->AddText(font,em,{bx+r-kw*.5f,by-em*.5f},gold,keys[i]);
        draw->AddText(font,em,{bx+2*r+em*.3f,by-em*.5f},ivory,captions[i]);
    }
}

void DrawSwitchLeaderboard(float em) {
    if (!switch_board_open) return;
    if (board_category>=0 && board_category<=3) { DrawLargeSwitchRankList(em); return; }
    auto* draw = ImGui::GetForegroundDrawList();
    const auto screen = ImGui::GetIO().DisplaySize;
    const float W = screen.x, H = screen.y, left = W * 0.15f, right = W * 0.85f;
    const ImU32 gold = IM_COL32(224, 191, 125, 255), ivory = IM_COL32(241, 230, 210, 255);
    ImFont* font = ImGui::GetFont();
    const auto centered = [&](float y, float size, ImU32 col, const char* txt) {
        const float width = font->CalcTextSizeA(size, FLT_MAX, 0, txt).x;
        draw->AddText(font, size, ImVec2((W - width) * .5f, y), col, txt);
    };
    draw->AddRectFilled(ImVec2(0,0), screen, IM_COL32(10,8,12,252));
    draw->AddRectFilled(ImVec2(left,H*.05f), ImVec2(right,H*.95f), IM_COL32(30,24,22,255), 5);
    draw->AddRect(ImVec2(left,H*.05f), ImVec2(right,H*.95f), gold, 5.0f, 2.0f, ImDrawFlags_None);
    centered(H*.075f, em*1.7f, gold, "온라인 순위표");
    if(board_category==5){
        centered(H*.20f,em*1.4f,gold,board_titles[board_category]);
        {
            centered(H*.36f,em*1.3f,ivory,switch_board_index<=BOSS_BATTLE_ENCOUNTERS ? boss_names[switch_board_index] : board_titles[switch_board_index-BOSS_BATTLE_ENCOUNTERS+1]);
            auto it=my_board_times.find(SwitchBoardId(switch_board_index));
            char result[64]="완료한 기록 없음";
            if(it!=my_board_times.end()){auto ms=it->second;if(switch_board_index>BOSS_BATTLE_ENCOUNTERS) std::snprintf(result,sizeof(result),"%u%s",ms,switch_board_index==BOSS_BATTLE_ENCOUNTERS+1?"종":switch_board_index==BOSS_BATTLE_ENCOUNTERS+2?"승":"개"); else std::snprintf(result,sizeof(result),"%u:%02u.%03u",ms/60000,ms/1000%60,ms%1000);}
            centered(H*.48f,em*1.65f,gold,result);
            centered(H*.85f,em,ivory,"좌우  종목 선택     B  뒤로");
        }
        return;
    }
    centered(H*.13f, em*1.05f, ivory, "1위부터 10위까지 표시됩니다 · 스위치 전용");
    const char* metrics[] = {"캐릭터 순위 · 한 캐릭터로 처치한 보스 종류","전투 기록 순위 · 보스 배틀 누적 승리","트로피 순위 · 획득 트로피"};
    const std::string board = board_category>=2 ? metrics[board_category-2] : board_category==1 ? boss_names[switch_board_index] : std::string("<  ") + boss_names[switch_board_index] + "  >";
    centered(H*.18f, em*1.3f, gold, board.c_str());
    std::vector<SwitchBoardRow> rows; std::string status;
    { auto& d = SwitchBoard(); std::lock_guard<std::mutex> lock(d.mutex);
      if (d.board == switch_board_index) { rows = d.rows; status = d.status; } else status = "A 버튼으로 새로고침"; }
    if(rows.size()>size_t(kBoardRankLimit)) rows.resize(kBoardRankLimit);
    if(board_category==4 && !rows.empty()) {
        trophy_player=std::clamp(trophy_player,0,int(rows.size())-1);
        const auto& player=rows[trophy_player];
        const unsigned total=kBoardTrophyCount;
        std::string header=std::to_string(trophy_player+1)+"위  "+player.name+"    "+std::to_string(player.ms)+"개";
        if(total && player.ms<=total) header+=" / "+std::to_string(total)+"개 ("+std::to_string(player.ms*100/total)+"%)";
        centered(H*.233f,em*1.60f,ivory,header.c_str());
        struct DisplayTrophy { int id; int grade; std::string name; };
        std::vector<DisplayTrophy> earned;
        int counts[5]{};
        for(int id:player.trophies) {
            char name[512]{};
            int grade=0;
            // Prefer the fixed Korean catalog; do not depend on the viewer's
            // trophy key, language file, or local unlock state.
            const auto* entry=BoardTrophyById(id);
            if(entry) {
                grade=entry->grade;
                ++counts[grade];
                earned.push_back({id,grade,entry->name});
            } else {
                trophy_runtime_board_metadata(id,name,sizeof(name),&grade);
                if(grade<1 || grade>4) grade=0;
                ++counts[grade];
                earned.push_back({id,grade,name[0]?name:"등록되지 않은 트로피"});
            }
        }
        const char* const grades[]={"등급 미확인","플래티넘","골드","실버","브론즈"};
        const ImU32 colors[]={ivory,IM_COL32(167,220,239,255),IM_COL32(233,196,93,255),IM_COL32(197,203,215,255),IM_COL32(199,140,94,255)};
        if(!earned.empty()) {
            std::string summary;
            for(int g=1;g<=4;++g) {
                if(g>1) summary+="  /  ";
                summary+=std::string(grades[g])+" "+std::to_string(counts[g]);
            }
            if(counts[0]) summary+=" / 미확인 "+std::to_string(counts[0]);
            centered(H*.286f,em*1.00f,ivory,summary.c_str());
        }
        const int pages=std::max(1,(int(earned.size())+kTrophyPageSize-1)/kTrophyPageSize);
        trophy_page=std::clamp(trophy_page,0,pages-1);
        if(earned.empty()) centered(H*.48f,em,ivory,"이 기록은 획득 개수만 등록되어 있습니다.");
        // Six larger cards per trophy page; this is not a player rank limit.
        const float gutter=em*.45f, tilew=(right-left-em*2-2*gutter)/3.f, tileh=H*.205f;
        for(int i=0;i<kTrophyPageSize;++i) {
            const int pos=trophy_page*kTrophyPageSize+i;
            if(pos>=int(earned.size())) break;
            const auto& t=earned[pos];
            const int n=std::min(3,int(earned.size())-trophy_page*kTrophyPageSize-(i/3)*3);
            const float roww=n*tilew+(n-1)*gutter;
            const float x=(W-roww)*.5f+(tilew+gutter)*(i%3), y=H*(.33f+.216f*(i/3));
            draw->AddRectFilled({x,y},{x+tilew,y+tileh},IM_COL32(30,25,25,255),em*.25f);
            draw->AddRect({x+1,y+1},{x+tilew-1,y+tileh-1},colors[t.grade],em*.25f);
            const float gradeSize=em*.88f, gradeY=y+tileh-gradeSize-em*.20f, nameY=gradeY-em*1.25f;
            const float side=std::max(1.f,std::min(tilew-em*.55f,nameY-y-em*.35f));
            const float ix=x+(tilew-side)*.5f, iy=y+em*.15f;
            if(auto* icon=BoardTrophyIcon(t.id)) {
                const float fit=side/std::max(icon->Width,icon->Height);
                const float iw=icon->Width*fit,ih=icon->Height*fit;
                draw->AddImage(icon->GetTexRef(),{ix+(side-iw)*.5f,iy+(side-ih)*.5f},{ix+(side+iw)*.5f,iy+(side+ih)*.5f});
            } else {
                DrawMenuIcon(draw,MenuIcon::Crystal,{ix+side*.5f,iy+side*.5f},side*.30f);
            }
            float ns=em*1.13f;
            const float avail=std::max(1.f,tilew-em*.35f);
            while(ns>em*.65f && font->CalcTextSizeA(ns,FLT_MAX,0,t.name.c_str()).x>avail) ns-=em*.04f;
            const float nw=font->CalcTextSizeA(ns,FLT_MAX,0,t.name.c_str()).x;
            const ImVec4 clip(x+em*.12f,nameY,x+tilew-em*.12f,gradeY);
            draw->AddText(font,ns,{x+(tilew-nw)*.5f,nameY},ivory,t.name.c_str(),nullptr,0,&clip);
            const float gw=font->CalcTextSizeA(gradeSize,FLT_MAX,0,grades[t.grade]).x;
            draw->AddText(font,gradeSize,{x+(tilew-gw)*.5f,gradeY},colors[t.grade],grades[t.grade]);
        }
        const std::string nav="상하  이전·다음 순위     좌우  트로피 페이지  "+std::to_string(trophy_page+1)+"/"+std::to_string(pages);
        centered(H*.775f,em,ivory,nav.c_str());
    }
    // Fit ten readable rows in the same panel, at 720p and docked resolutions.
    const float line=H*.0575f, row_gap=H*.003f;
    const float rankSize=std::min(em*1.50f,line*.65f);
    const float baseNameSize=std::min(em*1.65f,line*.68f);
    const float recordSize=std::min(em*1.58f,line*.67f);
    for(size_t i=0;board_category!=4 && i<rows.size() && i<size_t(kBoardRankLimit);++i) {
        const float y=H*.235f+float(i)*line, cy=y+(line-row_gap)*.5f;
        const float x=left+em, edge=right-em;
        const ImU32 rankColor=i==0?IM_COL32(246,206,105,255):i==1?IM_COL32(200,211,226,255):i==2?IM_COL32(209,149,99,255):gold;
        draw->AddRectFilled({x,y},{edge,y+line-row_gap},i%2==0?IM_COL32(60,47,34,255):IM_COL32(40,32,28,255),em*.18f);
        if(i<3) draw->AddRectFilled({x,y+row_gap},{x+em*.20f,y+line-row_gap*2},rankColor);
        char rank[16],time[32];
        std::snprintf(rank,sizeof(rank),"%02u",unsigned(i+1));
        const auto ms=rows[i].ms;
        if(board_category>=2) std::snprintf(time,sizeof(time),"%u%s",ms,board_category==3?"승":board_category==2?"종":"개");
        else std::snprintf(time,sizeof(time),"%u:%02u.%03u",ms/60000,(ms/1000)%60,ms%1000);
        draw->AddText(font,rankSize,{x+em*.70f,cy-rankSize*.5f},rankColor,rank);
        const float side=line-row_gap-em*.22f, cx=x+em*4.3f;
        if(auto* face=BoardPortrait(rows[i].klass)) {
            const float fit=side/float(std::max(face->Width,face->Height));
            const float fw=face->Width*fit,fh=face->Height*fit;
            draw->AddImage(face->GetTexRef(),{cx-fw*.5f,cy-fh*.5f},{cx+fw*.5f,cy+fh*.5f});
        }
        const float tw=font->CalcTextSizeA(recordSize,FLT_MAX,0,time).x;
        const float tx=edge-em*.8f-tw, nx=cx+side*.5f+em*.65f;
        float ns=baseNameSize;
        const float avail=std::max(1.f,tx-nx-em);
        while(ns>em*.95f && font->CalcTextSizeA(ns,FLT_MAX,0,rows[i].name.c_str()).x>avail) ns-=em*.05f;
        const ImVec4 clip(nx,y,tx-em*.45f,y+line-row_gap);
        draw->AddText(font,ns,{nx,cy-ns*.5f},ivory,rows[i].name.c_str(),nullptr,0,&clip);
        draw->AddText(font,recordSize,{tx,cy-recordSize*.5f},rankColor,time);
    }
    if (switch_board_confirm == 1) status = "X 다시 누르면 이름·보스 시간·처치 종수·승리·획득 트로피 목록 공개 (+ 버튼: 이름 바꾸기)";
    if (switch_board_confirm == 2) status = "Y 다시 누르면 서버 공개 기록 삭제 · 등록 중지";
    centered(H*.835f, em, gold, status.c_str());
    const char* keys[] = {"A","X","Y","B"};
    const char* captions[] = {"새로고침","기록 등록","기록 삭제","닫기"};
    for (int i=0;i<4;++i) {
        if(i==1 && !board_participating()) continue;
        const float x=left+(right-left)*(.05f+.24f*i), y=H*.91f;
        const float r=em*.58f;
        draw->AddCircleFilled(ImVec2(x+r,y),r,IM_COL32(50,37,23,255));
        draw->AddCircle(ImVec2(x+r,y),r,gold,20,1.3f);
        const float kw=font->CalcTextSizeA(em,FLT_MAX,0,keys[i]).x;
        draw->AddText(font,em,ImVec2(x+r-kw*.5f,y-em*.5f),gold,keys[i]);
        draw->AddText(font,em,ImVec2(x+2*r+em*.3f,y-em*.5f),ivory,captions[i]);
    }
}
