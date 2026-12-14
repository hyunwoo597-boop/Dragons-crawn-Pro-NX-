#include "comms_bridge.h"

#include <atomic>
#include <mutex>
#ifdef __SWITCH__
#include "nx/x64_exec.h"
#endif
#include <chrono>
#include <cstdio>
#include <cstring>

#include "comms_text.h"
#include "dcp_comms.h"
#include "guest_hook.h"

namespace {

constexpr uint32_t kUnitOwner = 0x1e0;
constexpr uint32_t kUnitSlot = 0xa70;
constexpr uint32_t kOwnerCategory = 0x2a0c;
constexpr uint32_t kHumanCategory = 1;
// PS4NX: each party slot's seat (a save record) says who plays it: -1 nobody, 0 this client, 1 another online player.
// unit->vtable[+0xd0]() is the game object, its +0x80 the seats (0x23b0 bytes each from +0xa8); made once per run.
constexpr uint64_t kUnitContextVirtual = 0xd0;
constexpr uint64_t kGameSeats = 0x80;
constexpr uint64_t kSeatBase = 0xa8;
constexpr uint64_t kSeatSize = 0x23b0;
constexpr uint64_t kSeatOwner = 0x21e0;
constexpr uint64_t kSeatFlags = 0x21e4;
constexpr uint32_t kSeatNotControlled = 1;
constexpr int kSeatUnknown = -2, kSeatLocal = 0, kSeatRemote = 1;
constexpr int64_t kRunningMs = 500;
constexpr int64_t kShowWindowMs = 4000;
constexpr int64_t kRetryMs = 250;
constexpr size_t kTextUnits = 48;
constexpr int kChatId = 250;           // PS4NX: a room chat line, its text in State::chat
constexpr size_t kChatUnits = 40;      // a balloon holds this much of a chat line, then "..."

// The greeting balloon function and the call in it that copies the message text into the balloon string.
constexpr int16_t kShowPrologue[] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x81,
                                     0xec, 0xd8, 0x02, 0x00, 0x00, 0x4c, 0x8b, 0x25, -1,   -1,   -1,   -1,   0x49, 0x89,
                                     0xfd, 0x49, 0x8b, 0x04, 0x24};
constexpr uint8_t kTextSite[] = {0x4c, 0x0f, 0x47, 0x75, 0x88, 0x4c, 0x89, 0xf6, 0xe8};
constexpr uint64_t kSiteWindow = 0x600;
constexpr uint8_t kCall = 0xe8;

struct State {
    CommsBridgeShowFn show = nullptr;
    uint64_t (*clock)() = nullptr;
    std::atomic<bool> installed{false};
    std::atomic<uint64_t> pending[dcp::comms::kSlots]{};
    std::atomic<int64_t> seen_ms[dcp::comms::kSlots]{};
    int64_t retry_ms[dcp::comms::kSlots]{};
    uint64_t showing_owner = 0;
    bool consumed = false;
    uint16_t text[kTextUnits]{};
    std::mutex chat_mutex;
    uint16_t chat[dcp::comms::kSlots][kTextUnits]{};
    // Member slot -> party slot, learnt from the online names in each human unit's owner.
    std::mutex name_mutex;
    char names[dcp::comms::kSlots][32]{};
    std::atomic<int> unit_of[dcp::comms::kSlots]{-1, -1, -1, -1};
    uint64_t scanned_owner[dcp::comms::kSlots]{};
    int64_t scanned_ms[dcp::comms::kSlots]{};
    // PS4NX: who plays each party slot as its seat last said, and this client's member slot.
    std::atomic<uint64_t> seats{0};
    std::atomic<int> seat_kind[dcp::comms::kSlots]{kSeatUnknown, kSeatUnknown, kSeatUnknown, kSeatUnknown};
    std::atomic<int64_t> seat_ms[dcp::comms::kSlots]{};
    std::atomic<int> local_member{-1};
};

State g;

int64_t NowMs() {
    if (g.clock) {
        return static_cast<int64_t>(g.clock());
    }
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}


#ifdef __SWITCH__
struct Anchor { float x, y; int64_t updated; };
std::mutex anchor_mutex;
Anchor anchors[4]{};
std::atomic<unsigned> requested{};
std::atomic<int64_t> request_time{};
uint8_t* voice_image = nullptr;

template<class T> T ReadField(uintptr_t base, size_t at) {
    T value;
    std::memcpy(&value, reinterpret_cast<const void*>(base + at), sizeof(value));
    return value;
}

// Check the guest routines and the call sites which establish the object layout.
unsigned head_offset, projection_offset, graphics_offset;
bool SupportsVoiceAnchor(uint8_t* image, uint64_t size,unsigned show) {
    if (size != 0x1238060) return false;
    struct Range { unsigned start, length, hash; };
    constexpr Range original[] = {{0x2e7bc7,95,0x4e73eb4fu},{0x29a790,174,0x85da4be2u},{0x56f800,160,0x7ce54c73u},{0x538dd1,50,0xfbeb8dafu},{0x280d20,12,0x166c2150u}};
    constexpr Range update[] = {{0x2e7f97,95,0xc00276bu},{0x29ab30,174,0x942674f9u},{0x56f660,160,0x98b07551u},{0x538d31,50,0xe39f1442u},{0x281080,12,0x166c2150u}};
    bool updated=show==0x2e7ba0;
    if (!updated && show!=0x2e77d0) return false;
    for (auto range : updated ? update : original) {
        uint32_t hash = 2166136261u;
        for (unsigned i=0; i<range.length; ++i) hash = (hash ^ image[range.start+i])*16777619u;
        if (hash != range.hash) return false;
    }
    head_offset=updated ? 0x29ab30 : 0x29a790;
    projection_offset=updated ? 0x56f660 : 0x56f800;
    graphics_offset=updated ? 0xebc448 : 0xebc468;
    return true;
}

void CaptureVoiceAnchor(uintptr_t owner, int slot, int64_t now) {
    if (!voice_image || !(requested.load() & (1u<<slot)) || now-request_time.load()>150) return;
    auto link = ReadField<uintptr_t>(owner, 0x998);
    auto scene = link ? ReadField<uintptr_t>(link, 0x20) : 0;
    auto balloon = scene ? ReadField<uintptr_t>(scene, 0x78) : 0;
    auto layer = balloon ? ReadField<uintptr_t>(balloon, 0x70) : 0;
    auto camera = layer ? ReadField<uintptr_t>(layer, 0x20) : 0;
    auto actor = ReadField<uintptr_t>(owner, 0x3e8+0x78);
    auto graphics = ReadField<uintptr_t>((uintptr_t)voice_image, graphics_offset);
    if (!actor || !camera || !graphics || !ReadField<uintptr_t>(graphics,0x40)) return;
    const unsigned camera_id = ReadField<unsigned>(camera,0x500);
    alignas(16) float offset[4]{};
    NX_GUEST_CALL(voice_image+head_offset,offset,owner,0,0);
    alignas(16) float point[4] = {ReadField<float>(actor,8)+offset[0],
        ReadField<float>(actor,12)+ReadField<float>(actor,16)+offset[1]-60,0,1};
    // Project with w=1 as required for a position. Validate the camera index separately.
    auto cameras = ReadField<uintptr_t>(graphics,0x40);
    auto first = ReadField<uintptr_t>(cameras,0x20), end = ReadField<uintptr_t>(cameras,0x28);
    if (!first || end<=first || camera_id >= (end-first)/0xb30) return;
    NX_GUEST_CALL(voice_image+projection_offset,point,camera_id,1920,1080);
    if (!(point[0]>=0 && point[0]<=1920 && point[1]>=0 && point[1]<=1080)) return;
    std::lock_guard<std::mutex> lock(anchor_mutex);
    anchors[slot] = {point[0]/1920,point[1]/1080,now};
}
#endif

bool MatchesAt(const uint8_t* image, const int16_t* pattern, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        if (pattern[i] >= 0 && image[i] != static_cast<uint8_t>(pattern[i])) {
            return false;
        }
    }
    return true;
}

} // namespace

extern "C" {

int comms_bridge_locate(const uint8_t* image, uint64_t size, CommsBridgeSites* sites) {
    constexpr size_t kLength = sizeof(kShowPrologue) / sizeof(kShowPrologue[0]);
    if (!image || !sites || size < kSiteWindow + kLength) {
        return 0;
    }
    uint64_t show = 0;
    size_t found = 0;
    for (uint64_t at = 0; at + kSiteWindow < size; ++at) {
        if (image[at] == 0x55 && MatchesAt(image + at, kShowPrologue, kLength)) {
            show = at;
            ++found;
        }
    }
    if (found != 1) {
        return 0;
    }
    uint64_t call = 0;
    found = 0;
    for (uint64_t at = show; at + sizeof(kTextSite) + 4 <= show + kSiteWindow; ++at) {
        if (std::memcmp(image + at, kTextSite, sizeof(kTextSite)) == 0) {
            call = at + sizeof(kTextSite) - 1;
            ++found;
        }
    }
    if (found != 1) {
        return 0;
    }
    size_t callers = 0;
    for (uint64_t at = 0; at + 5 <= size; ++at) {
        if (image[at] != kCall) {
            continue;
        }
        int32_t rel;
        std::memcpy(&rel, image + at + 1, sizeof(rel));
        if (static_cast<int64_t>(at) + 5 + rel == static_cast<int64_t>(show)) {
            ++callers;
        }
    }
    if (callers != 1) {
        return 0;
    }
    sites->show = static_cast<uint32_t>(show);
    sites->text_call = static_cast<uint32_t>(call);
    return 1;
}

size_t comms_bridge_stub_bytes(void) {
    return guest_hook_stub_size();
}

void GUEST_HOOK_ABI comms_bridge_text_hook(GuestRegs* regs) {
    if (g.showing_owner == 0 || regs->r13 != g.showing_owner) {
        return;
    }
    regs->rsi = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(g.text));
    g.consumed = true;
}

void comms_bridge_attach(CommsBridgeShowFn show, uint64_t (*clock)(void)) {
    g.show = show;
    g.clock = clock;
    g.installed.store(show != nullptr);
}

int comms_bridge_install(uint8_t* image, uint64_t size, uint64_t entry, const CommsBridgeSites* sites, uint8_t* stubs,
                         size_t stubs_size) {
    if (!image || !sites || sites->show >= size || sites->text_call <= sites->show ||
        sites->text_call - sites->show >= kSiteWindow || sites->text_call + 5ull > size || image[sites->text_call] != kCall) {
        return 0;
    }
    GuestHook hook{"comms text", sites->text_call, 5, {}, comms_bridge_text_hook};
    std::memcpy(hook.original, image + sites->text_call, 5);
    const GuestImageId id{size, entry};
    size_t bad = 0;
    const GuestHookStatus status = guest_hooks_install(image, size, entry, &id, &hook, 1, stubs, stubs_size, &bad);
    if (status != GUEST_HOOK_OK) {
        std::printf("Comms Wheel: not installed, %s\n", guest_hook_status_text(status));
        return 0;
    }
#ifdef __SWITCH__
    voice_image = SupportsVoiceAnchor(image,size,sites->show) ? image : nullptr;
#endif
    comms_bridge_attach(GUEST_FN(CommsBridgeShowFn, reinterpret_cast<uintptr_t>(image) + sites->show), nullptr);
    std::printf("Comms Wheel: native greeting balloon at 0x%x, text hook at 0x%x\n", sites->show, sites->text_call);
    return 1;
}

int comms_bridge_active(void) {
    return g.installed.load() ? 1 : 0;
}

void comms_bridge_set_member_name(int member_slot, const char* name) {
    if (member_slot < 0 || member_slot >= dcp::comms::kSlots) return;
    std::lock_guard<std::mutex> lock(g.name_mutex);
    if (std::strncmp(g.names[member_slot], name ? name : "", sizeof(g.names[member_slot]) - 1) == 0) return;
    std::snprintf(g.names[member_slot], sizeof(g.names[member_slot]), "%s", name ? name : "");
    g.unit_of[member_slot].store(-1);
    for (uint64_t& owner : g.scanned_owner) owner = 0; // look again with the new names
}

void comms_bridge_set_local_member(int member_slot) {
    g.local_member.store(member_slot >= 0 && member_slot < dcp::comms::kSlots ? member_slot : -1);
}

int comms_bridge_unit_slot_of(int member_slot) {
    if (member_slot < 0 || member_slot >= dcp::comms::kSlots) return member_slot;
    const int unit = g.unit_of[member_slot].load();
    const int fallback = unit >= 0 ? unit : member_slot;
    // The seats: this client's own messages go to its one local seat; another player's to the member slot when that
    // seat is played from elsewhere, else to the only seat played from elsewhere. Seats seen in the last 5 s count.
    const int64_t now = NowMs();
    int local = -1, locals = 0, remote = -1, remotes = 0;
    int kind[dcp::comms::kSlots];
    for (int s = 0; s < dcp::comms::kSlots; ++s) {
        kind[s] = now - g.seat_ms[s].load() <= 5000 ? g.seat_kind[s].load() : kSeatUnknown;
        if (kind[s] == kSeatLocal) local = s, ++locals;
        if (kind[s] == kSeatRemote) remote = s, ++remotes;
    }
    const int me = g.local_member.load();
    if (me < 0) return fallback;
    if (member_slot == me) {
        if (kind[member_slot] == kSeatLocal) return member_slot;
        return locals == 1 ? local : fallback;
    }
    if (kind[member_slot] == kSeatRemote) return member_slot;
    return remotes == 1 ? remote : fallback;
}

void comms_bridge_show(int slot, int id) {
    slot = comms_bridge_unit_slot_of(slot);
    if (!g.installed.load() || slot < 0 || slot >= dcp::comms::kSlots || !dcp::comms::ValidId(id)) {
        return;
    }
    g.pending[slot].store((static_cast<uint64_t>(NowMs()) << 8) | static_cast<uint64_t>(id + 1));
}

void comms_bridge_show_text(int slot, const char* utf8) {
    slot = comms_bridge_unit_slot_of(slot);
    if (!g.installed.load() || slot < 0 || slot >= dcp::comms::kSlots || !utf8 || !*utf8) {
        return;
    }
    uint16_t out[kTextUnits]{};
    size_t n = 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8);
    while (*p && n < kChatUnits) {
        uint32_t cp = *p++;
        int extra = cp >= 0xf0 ? 3 : cp >= 0xe0 ? 2 : cp >= 0xc0 ? 1 : 0;
        cp = extra == 3 ? cp & 0x07 : extra == 2 ? cp & 0x0f : extra == 1 ? cp & 0x1f : cp;
        while (extra-- > 0 && (*p & 0xc0) == 0x80) cp = (cp << 6) | (*p++ & 0x3f);
        if (cp >= 0x10000 || cp < 0x20) continue; // the game's font has no emoji; no control characters
        out[n++] = static_cast<uint16_t>(cp);
    }
    if (*p) {
        for (int i = 0; i < 3 && n + 1 < kTextUnits; ++i) out[n++] = '.';
    }
    out[n] = 0;
    {
        std::lock_guard<std::mutex> lock(g.chat_mutex);
        std::memcpy(g.chat[slot], out, sizeof(out));
    }
    g.pending[slot].store((static_cast<uint64_t>(NowMs()) << 8) | static_cast<uint64_t>(kChatId + 1));
}

int comms_bridge_unit_running(int slot) {
    slot = comms_bridge_unit_slot_of(slot);
    if (!g.installed.load() || slot < 0 || slot >= dcp::comms::kSlots) {
        return 0;
    }
    const int64_t seen = g.seen_ms[slot].load();
    return seen != 0 && NowMs() - seen <= kRunningMs ? 1 : 0;
}

void comms_bridge_unit_tick(uint64_t unit) {
    if (!g.installed.load() || unit == 0) {
        return;
    }
    uint64_t owner;
    std::memcpy(&owner, reinterpret_cast<const void*>(static_cast<uintptr_t>(unit + kUnitOwner)), sizeof(owner));
    if (owner == 0) {
        return;
    }
    uint32_t category;
    std::memcpy(&category, reinterpret_cast<const void*>(static_cast<uintptr_t>(owner + kOwnerCategory)), sizeof(category));
    int32_t slot;
    std::memcpy(&slot, reinterpret_cast<const void*>(static_cast<uintptr_t>(unit + kUnitSlot)), sizeof(slot));
    if ((category & kHumanCategory) == 0 || slot < 0 || slot >= dcp::comms::kSlots) {
        return;
    }
    const int64_t now = NowMs();
    g.seen_ms[slot].store(now);
    // PS4NX: who plays this party slot, from its seat (looked up once, then read every few seconds).
    if (now - g.seat_ms[slot].load() > 1000) {
        uint64_t seats = g.seats.load();
        if (seats == 0) {
            using Virtual = uint64_t(GUEST_HOOK_ABI*)(uint64_t);
            uint64_t vtable = 0, method = 0, game = 0;
            std::memcpy(&vtable, reinterpret_cast<const void*>(static_cast<uintptr_t>(unit)), sizeof(vtable));
            if (vtable >= 0x10000 && !(vtable & 7))
                std::memcpy(&method, reinterpret_cast<const void*>(static_cast<uintptr_t>(vtable + kUnitContextVirtual)), sizeof(method));
            if (method >= 0x10000) game = GUEST_FN(Virtual, method)(unit);
            if (game >= 0x10000 && !(game & 7))
                std::memcpy(&seats, reinterpret_cast<const void*>(static_cast<uintptr_t>(game + kGameSeats)), sizeof(seats));
            if (seats < 0x10000 || (seats & 7)) seats = 0;
            g.seats.store(seats);
        }
        if (seats) {
            const uint64_t seat = seats + kSeatBase + static_cast<uint64_t>(slot) * kSeatSize;
            int32_t who;
            uint32_t flags;
            std::memcpy(&who, reinterpret_cast<const void*>(static_cast<uintptr_t>(seat + kSeatOwner)), sizeof(who));
            std::memcpy(&flags, reinterpret_cast<const void*>(static_cast<uintptr_t>(seat + kSeatFlags)), sizeof(flags));
            // An AI ally's seat is local but not controlled; only slot 0 is played without that test.
            const int kind = who == 1 ? kSeatRemote : who == 0 && (slot == 0 || !(flags & kSeatNotControlled)) ? kSeatLocal : -1;
            if (g.seat_kind[slot].exchange(kind) != kind) {
                static int logged = 0;
                if (logged < 32) {
                    ++logged;
                    std::printf("Comms Wheel: party slot %d is played %s\n", slot,
                                kind == kSeatLocal ? "here" : kind == kSeatRemote ? "by another player" : "by nobody (AI or empty)");
                }
            }
        }
        g.seat_ms[slot].store(now);
    }
    // Which member's character this is: its owner holds that player's online name (checked again every few seconds).
    if (g.scanned_owner[slot] != owner || now - g.scanned_ms[slot] > 3000) {
        g.scanned_owner[slot] = owner;
        g.scanned_ms[slot] = now;
        std::lock_guard<std::mutex> lock(g.name_mutex);
        const char* bytes = reinterpret_cast<const char*>(static_cast<uintptr_t>(owner));
        constexpr size_t kScan = 0x2a00; // inside the owner: its category field is at 0x2a0c
        // Only an owner holding exactly one room member's name counts: one that lists the whole party says nothing.
        int matched = -1, matches = 0;
        for (int member = 0; member < dcp::comms::kSlots; ++member) {
            const size_t len = std::strlen(g.names[member]);
            if (len < 3) continue;
            bool found = false;
            for (size_t at = 0; at + len < kScan && !found; ++at) {
                found = bytes[at] == g.names[member][0] && std::memcmp(bytes + at, g.names[member], len) == 0 &&
                        bytes[at + len] == 0 && (at == 0 || bytes[at - 1] == 0);
            }
            if (found) {
                matched = member;
                ++matches;
            }
        }
        if (matches == 1) {
            // A party slot belongs to one member: forget any other member mapped to it.
            for (int other = 0; other < dcp::comms::kSlots; ++other) {
                if (other != matched && g.unit_of[other].load() == slot) g.unit_of[other].store(-1);
            }
            static int logged = 0;
            if (g.unit_of[matched].exchange(slot) != slot && logged < 32) {
                ++logged;
                std::printf("Comms Wheel: member slot %d (%s) is party slot %d\n", matched, g.names[matched], slot);
            }
        } else if (matches > 1) {
            static int logged = 0;
            if (logged < 4) {
                ++logged;
                std::printf("Comms Wheel: party slot %d holds %d players' names, not used to place balloons\n", slot, matches);
            }
        }
    }
#ifdef __SWITCH__
    CaptureVoiceAnchor(owner,slot,now);
#endif
    const uint64_t queued = g.pending[slot].load();
    if (queued == 0 || now < g.retry_ms[slot]) {
        return;
    }
    const int id = static_cast<int>(queued & 0xff) - 1;
    uint64_t expected = queued;
    const bool chat = id == kChatId;
    if (now - static_cast<int64_t>(queued >> 8) > kShowWindowMs || (!chat && !dcp::comms::ValidId(id))) {
        g.pending[slot].compare_exchange_strong(expected, 0);
        std::printf("Comms Wheel: %s for slot %d was not shown, the game's balloon refused it\n",
                    chat ? "chat" : dcp::comms::IdKey(id), slot);
        return;
    }
    if (chat) {
        std::lock_guard<std::mutex> lock(g.chat_mutex);
        std::memcpy(g.text, g.chat[slot], sizeof(g.text));
    } else if (comms_text_game_utf16(id, g.text, kTextUnits) == 0) {
        g.pending[slot].store(0);
        return;
    }
    g.consumed = false;
    g.showing_owner = owner;
    g.show(owner);
    g.showing_owner = 0;
    if (g.consumed) {
        g.pending[slot].compare_exchange_strong(expected, 0);
        std::printf("Comms Wheel: %s shown on slot %d\n", chat ? "chat" : dcp::comms::IdKey(id), slot);
    } else {
        g.retry_ms[slot] = now + kRetryMs;
    }
}

#ifdef __SWITCH__
void voice_anchor_request(unsigned mask) {
    request_time.store(NowMs());
    requested.store(mask);
}
int voice_anchor_get(unsigned slot,float* x,float* y) {
    if (slot>=4) return 0;
    std::lock_guard<std::mutex> lock(anchor_mutex);
    const Anchor a=anchors[slot];
    if (!a.updated || NowMs()-a.updated>100) return 0;
    *x=a.x; *y=a.y;
    return 1;
}
#endif
} // extern "C"
