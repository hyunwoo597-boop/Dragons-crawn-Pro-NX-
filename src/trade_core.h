#pragma once
// Pure multi-item trade logic (format 11): proposals, hashes, confirmation
// state. No file, network or save access here so it can be host-tested.
// The wire/ticket/apply machinery lives in launcher/party_trade.inl.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "bag_preview.h"
#include "net/crypto.h"

namespace dcp::trade {

inline constexpr int kMaxItems = 3;
inline constexpr uint32_t kGoldCap = 99999999u;
using Cell = std::array<uint8_t, 84>;
using Hash = std::array<uint8_t, 32>;

struct TradeItem {
    Cell record{};
    uint8_t source = 255; // source character class, 6 = warehouse
    bool operator==(const TradeItem&) const = default;
};

struct Proposal {
    uint8_t count = 0;
    uint32_t gold = 0;
    std::array<TradeItem, kMaxItems> items{};
    bool empty() const { return count == 0 && gold == 0; }
    bool operator==(const Proposal&) const = default;
};

// Option padding bytes 2..3 of each 8-byte slot are opaque; the single-gift
// flow zeroes them before sending so both sides hash identical bytes.
inline Cell normalized(Cell c) {
    for (int i = 0; i < 64; i += 8) c[i + 2] = c[i + 3] = 0;
    return c;
}

inline bool abnormal_item(const Cell& c) {
    return dcgift::AbnormalItem(c.data());
}

// Structural eligibility. Bit31 starter gear is hard-blocked even
// with a signature (Inspect rejects it; the flag mask below also
// requires bit29 only). Abnormal
// items (strength >200/negative/non-integer, duplicate option ID, or
// colored-option count over the limit; see dcgift::AbnormalReason) are
// eligible only when allow_abnormal: a valid developer signature
// covers the proposal.
inline bool eligible_item(const Cell& c, bool allow_abnormal) {
    if (c[76] != 0 || c[77] != 1 || c[79] > 5) return false;
    if (!allow_abnormal && abnormal_item(c)) return false;
    auto r = dcgift::Inspect(c.data());
    const auto f = dcgift::load32(c.data() + 64);
    return r.kind == dcgift::Kind::Unworn && (f & 0xe0000000u) == 0x20000000u &&
           r.count <= 8 && r.level <= 256 &&
           r.current > 0 && r.maximum <= 10000000 && c[82] == 255;
}

inline bool proposal_has_abnormal(const Proposal& p) {
    for (int i = 0; i < p.count && i < kMaxItems; ++i)
        if (abnormal_item(p.items[i].record)) return true;
    return false;
}

// Structural validation that does not need the save file. Position-level
// checks (duplicate cells, worn/locked, warehouse space, balance) happen
// against the live inventory in the backend.
inline bool proposal_basic_ok(const Proposal& p, bool allow_abnormal) {
    if (p.count > kMaxItems || p.gold > kGoldCap) return false;
    for (int i = 0; i < p.count; ++i) {
        if (p.items[i].source > 6) return false;
        if (!eligible_item(p.items[i].record, allow_abnormal)) return false;
        int id = int(dcgift::load32(p.items[i].record.data() + 64) & 0x1ffffffu);
        // Warehouse items (source 6) may be any class's gear; bag items must
        // be plausible for the source class, mirroring offer_mode().
        if (p.items[i].source < 6) {
            // possible() lives in gift_items.h; replicate its rule here to
            // keep this header free of the inventory types.
            if (id < 187 || id > 488) return false;
            if (id <= 348) {
                if ((id - 187) / 27 != p.items[i].source) return false;
            } else if (id <= 374) {
                if (p.items[i].source != 0) return false;
            }
        }
    }
    return true;
}

inline bool gold_ok(uint32_t my_gold, uint32_t give, uint32_t receive) {
    if (give > my_gold || give > kGoldCap || receive > kGoldCap) return false;
    return uint64_t(my_gold) - give + receive <= kGoldCap;
}

inline Hash proposal_hash(const Proposal& p) {
    // Domain-separated so a proposal hash can never collide with the
    // single-item hash used by format 10.
    std::array<uint8_t, 16 + 4 + kMaxItems * 85> buf{};
    size_t n = 0;
    const char* tag = "DCP-TRADE11-PROP";
    std::memcpy(buf.data(), tag, 16); n = 16;
    buf[n++] = p.count;
    for (int i = 0; i < 4; ++i) buf[n++] = uint8_t(p.gold >> (8 * i));
    for (int i = 0; i < p.count && i < kMaxItems; ++i) {
        buf[n++] = p.items[i].source;
        Cell c = normalized(p.items[i].record);
        std::memcpy(buf.data() + n, c.data(), 84); n += 84;
    }
    return net::sha256(buf.data(), n);
}

// Binds both proposals to the room, both accounts and the trade id.
// Ordered by account so both sides compute the same value.
inline Hash combined_hash(uint64_t room, uint64_t acct_a, const Hash& hash_a,
                          uint64_t acct_b, const Hash& hash_b, uint64_t trade_id) {
    std::array<uint8_t, 16 + 8 * 4 + 64> buf{};
    size_t n = 0;
    const char* tag = "DCP-TRADE11-BOTH";
    std::memcpy(buf.data(), tag, 16); n = 16;
    auto put64 = [&](uint64_t v) { for (int i = 0; i < 8; ++i) buf[n++] = uint8_t(v >> (8 * i)); };
    put64(room); put64(trade_id);
    if (acct_a < acct_b) {
        put64(acct_a); std::memcpy(buf.data() + n, hash_a.data(), 32); n += 32;
        put64(acct_b); std::memcpy(buf.data() + n, hash_b.data(), 32); n += 32;
    } else {
        put64(acct_b); std::memcpy(buf.data() + n, hash_b.data(), 32); n += 32;
        put64(acct_a); std::memcpy(buf.data() + n, hash_a.data(), 32); n += 32;
    }
    return net::sha256(buf.data(), n);
}

// Message a developer signature covers: this exact proposal, from this
// signer, to this peer, in this room and trade. Replay into another
// trade/room/peer does not verify.
inline Hash signature_message(uint64_t room, uint64_t signer, uint64_t peer,
                              uint64_t trade_id, const Hash& prop_hash) {
    std::array<uint8_t, 16 + 8 * 4 + 32> buf{};
    size_t n = 0;
    const char* tag = "DCP-TRADE11-SIGN";
    std::memcpy(buf.data(), tag, 16); n = 16;
    auto put64 = [&](uint64_t v) { for (int i = 0; i < 8; ++i) buf[n++] = uint8_t(v >> (8 * i)); };
    put64(room); put64(signer); put64(peer); put64(trade_id);
    std::memcpy(buf.data() + n, prop_hash.data(), 32); n += 32;
    return net::sha256(buf.data(), n);
}

// The header packet carries only the first 16 bytes of the proposal
// hash. Completeness is judged against that prefix; the full hash is
// recomputed locally from the assembled proposal. (Comparing the
// zero-padded 16-byte prefix against the full 32-byte hash made every
// peer proposal permanently "incomplete" in trade1.)
inline bool hash_prefix_matches(const Hash& full, const uint8_t* prefix16) {
    return std::memcmp(full.data(), prefix16, 16) == 0;
}
inline bool proposal_assembled(const Proposal& p, uint8_t got_mask,
                               const uint8_t* hash_prefix16) {
    if (p.count > kMaxItems) return false;
    uint8_t want = uint8_t((1u << p.count) - 1);
    if ((got_mask & want) != want) return false;
    return hash_prefix_matches(proposal_hash(p), hash_prefix16);
}

// Proposal selection list (up to 3 cells), keyed by an opaque cell key
// the UI encodes. Toggle returns 1 added, -1 removed, 0 already full.
struct Selection {
    std::array<uint64_t, kMaxItems> keys{};
    int count = 0;
    bool contains(uint64_t key) const {
        for (int i = 0; i < count; ++i) if (keys[i] == key) return true;
        return false;
    }
    int toggle(uint64_t key) {
        for (int i = 0; i < count; ++i) if (keys[i] == key) {
            for (int j = i + 1; j < count; ++j) keys[j - 1] = keys[j];
            --count;
            return -1;
        }
        if (count >= kMaxItems) return 0;
        keys[count++] = key;
        return 1;
    }
    void clear() { count = 0; }
};

// Two-step agreement bookkeeping. Each side first locks its proposal
// list with the 제안 (propose) button; 확인 (confirm) is only possible
// once BOTH sides have locked. Any proposal change on either side
// cancels both locks and both confirmations. A peer lock/confirm only
// counts for the exact (seq, hash) pair it names.
struct ConfirmState {
    uint32_t my_seq = 0, peer_seq = 0;
    Hash my_hash{}, peer_hash{};
    bool my_locked = false, peer_locked = false;
    bool my_confirm = false, peer_confirm = false;
    bool have_peer = false;
    // Monotonic counter on the peer's lock/confirm packets. Locking does
    // not change the proposal seq/hash, so without this a delayed
    // pre-lock "unlocked" packet is indistinguishable from a genuine
    // unlock and could clear a lock the peer still holds (asymmetric
    // 제안 display on device). 0 = legacy peer without a counter.
    uint64_t peer_ctr = 0;
    // A peer lock/confirm that arrived before their proposal finished
    // assembling (or before my current proposal reached them). Applied
    // as soon as the exact hash pair it names is current.
    struct Pending {
        bool valid = false, locked = false, confirmed = false;
        std::array<uint8_t, 16> their_prefix{}, seen_my_prefix{};
        uint64_t ctr = 0;
    } pending{};

    void clear_agreement() {
        my_locked = peer_locked = my_confirm = peer_confirm = false;
    }
    bool apply_pending() {
        if (!pending.valid || !have_peer ||
            !hash_prefix_matches(peer_hash, pending.their_prefix.data()) ||
            !hash_prefix_matches(my_hash, pending.seen_my_prefix.data()) ||
            pending.ctr <= peer_ctr)
            return false;
        peer_ctr = pending.ctr;
        peer_locked = pending.locked;
        peer_confirm = pending.locked && pending.confirmed;
        if (!peer_locked) my_confirm = false;
        pending.valid = false;
        return true;
    }
    void my_proposal_changed(uint32_t seq, const Hash& hash) {
        my_seq = seq; my_hash = hash;
        clear_agreement();
        apply_pending();
    }
    // Record my current proposal identity without cancelling agreement
    // (e.g. pressing 제안 on an untouched list). Content changes go
    // through my_proposal_changed instead.
    void note_my_proposal(uint32_t seq, const Hash& hash) {
        my_seq = seq; my_hash = hash;
        apply_pending();
    }
    // Returns true when the peer proposal content actually changed.
    // Same hash with a newer seq is the same list re-sent: keep locks.
    bool peer_proposal_seen(uint32_t seq, const Hash& hash) {
        bool changed = !have_peer || hash != peer_hash;
        peer_seq = seq; peer_hash = hash; have_peer = true;
        if (changed) clear_agreement();
        apply_pending();
        return changed;
    }
    void set_my_locked(bool on) {
        my_locked = on;
        if (!on) my_confirm = false;
    }
    bool both_locked() const { return have_peer && my_locked && peer_locked; }
    bool set_my_confirm(bool on) {
        if (on && !both_locked()) return false;
        my_confirm = on;
        return true;
    }
    // A peer lock/confirm counts only for the exact hash pair it names.
    // Seq numbers are advisory: identical content re-sent under a new
    // seq is still the proposal the peer locked. Mismatched or early
    // packets never clear current state; with a counter they are held
    // as pending and applied when their pair becomes current.
    bool peer_state_seen_prefix(const uint8_t* their_prefix16,
                                const uint8_t* seen_my_prefix16,
                                bool locked, bool confirmed,
                                uint64_t ctr = 0) {
        if (ctr && ctr <= peer_ctr) return false; // stale or duplicate
        if (have_peer &&
            hash_prefix_matches(peer_hash, their_prefix16) &&
            hash_prefix_matches(my_hash, seen_my_prefix16)) {
            if (ctr) peer_ctr = ctr;
            peer_locked = locked;
            peer_confirm = locked && confirmed;
            if (!peer_locked) my_confirm = false;
            if (pending.valid && pending.ctr <= peer_ctr)
                pending.valid = false;
            return true;
        }
        if (ctr && (!pending.valid || ctr > pending.ctr)) {
            pending.valid = true;
            pending.locked = locked;
            pending.confirmed = confirmed;
            std::copy_n(their_prefix16, 16, pending.their_prefix.begin());
            std::copy_n(seen_my_prefix16, 16, pending.seen_my_prefix.begin());
            pending.ctr = ctr;
        }
        return false;
    }
    bool peer_state_seen(uint32_t their_seq, const Hash& their_hash,
                         uint32_t seen_my_seq, const Hash& seen_my_hash,
                         bool locked, bool confirmed, uint64_t ctr = 0) {
        (void)their_seq; (void)seen_my_seq;
        return peer_state_seen_prefix(their_hash.data(), seen_my_hash.data(),
                                      locked, confirmed, ctr);
    }
    bool both_confirmed() const {
        return both_locked() && my_confirm && peer_confirm;
    }
    // The peer recorded a ticket whose combined hash matches the exact
    // proposal pair currently on screen. Recording only happens after
    // the peer saw BOTH confirmations for that pair, so this is proof
    // of the peer's lock+confirm even if every confirm packet was lost
    // (the recorded side used to stop sending confirm state, leaving
    // the other side with its own confirm checked, the peer's confirm
    // unchecked, and no way to ever record: W01 deadlock).
    void peer_recorded_seen() {
        if (!have_peer) return;
        peer_locked = true;
        peer_confirm = true;
    }
    // Peer restarted its session (new nonce after closing/reopening
    // the menu): its state counter restarts from zero, so keeping the
    // old peer_ctr would silently drop every fresh lock/confirm
    // packet as "stale" and the two screens would disagree forever.
    // Confirmations were bound to the old trade id, so the whole
    // agreement resets; proposals must be re-seen under the new id.
    void peer_session_reset() {
        clear_agreement();
        have_peer = false;
        peer_ctr = 0;
        pending = Pending{};
    }
    void reset() { *this = ConfirmState{}; }
};

// Once I have confirmed, my list is frozen: the peer may already have
// recorded a ticket based on my confirmation, and changing the list
// afterwards would strand them in W01 with a ticket I no longer match.
// Un-confirm first (확인 row toggle / B) to edit again.
inline bool proposal_change_allowed(bool my_confirm, bool unchanged) {
    return unchanged || !my_confirm;
}

// Post-confirm convergence rules (host-tested). A peer abort must never
// delete a ticket once we recorded it, and never interrupts an apply
// already queued into the game saver: that asymmetry (one side applied,
// other side rolled back) is how items duplicate or vanish.
enum class AbortAction { Ignore, HoldStored, ResetIdle };
inline AbortAction abort_action(bool stored, bool applied, bool apply_started) {
    if (applied || apply_started) return AbortAction::Ignore;
    if (stored) return AbortAction::HoldStored;
    return AbortAction::ResetIdle;
}
// Recording a ticket is retried for this long before the trade is
// declared failed and an abort is sent; transient save-file changes
// (autosave revision bump, file changing mid-read) must not kill a
// trade both sides already confirmed.
inline constexpr uint64_t kRecordRetryMs = 20000;
inline bool record_retry_expired(uint64_t since, uint64_t now) {
    return since && now - since >= kRecordRetryMs;
}

// Gold keyboard: the system number-pad applet suspends the typing
// side long enough that the lobby drops them from the room, so the
// peer transiently sees members==1 and used to show the misleading
// "exactly two members" warning (and lose the trade session). The
// typing side announces code 25 before opening the keyboard; while
// that announcement is fresh the peer shows "상대 골드 입력 중" and
// keeps the session instead. A real party change (third member, room
// gone, or the announcement expiring) still warns as before.
inline constexpr uint64_t kPeerTypingMs = 120000;
inline constexpr uint64_t kMemberGraceMs = 20000;
inline bool peer_typing_active(uint64_t until, uint64_t now) {
    return until && now < until;
}
// Suppress the member-count warning only while the peer is known to
// be typing gold, or for a short grace after members first dropped
// (typing packet lost / member flap). Never for members > 2.
inline bool member_warning_suppressed(int members, uint64_t typing_until,
                                      uint64_t dropped_since, uint64_t now) {
    if (members > 2) return false;
    if (peer_typing_active(typing_until, now)) return true;
    return dropped_since && now - dropped_since < kMemberGraceMs;
}

// Durable-phase progress code for the current ticket: 20 recorded,
// 21 applied (my save done), 22 ack (my save done AND I saw the
// peer's applied). Completion needs applied + peer applied + ack.
inline uint8_t durable_code(bool applied, bool peer_applied) {
    return applied ? (peer_applied ? 22 : 21) : 20;
}

// Trailing ack for a finished trade. The side that completes first
// must keep retransmitting code 22 with the ORIGINAL trade id and
// combined hash until the peer proves it also completed (its own
// code 22 for the same id). trade6 reset the round first and then
// recomputed the combined hash from the now-empty proposals, sending
// a bogus code 20 the waiting side rightly rejected: one screen said
// "거래 완료", the other waited in "상대 확인 중" forever. The ack
// identity therefore survives round resets, menu reopen (re-adopted
// from the party11_done_<id> history ticket) and the start of the
// next trade, where it is interleaved with the new proposal packets.
struct TrailingAck {
    uint64_t id = 0;
    Hash combined{};
    uint32_t round = 0;
    bool peer_done = false;
    void finish(uint64_t trade_id, const Hash& comb, uint32_t r) {
        id = trade_id; combined = comb; round = r; peer_done = false;
    }
    bool pending() const { return id && !peer_done; }
    bool matches(uint64_t trade_id, const uint8_t* combined_prefix16) const {
        return id && trade_id == id &&
               hash_prefix_matches(combined, combined_prefix16);
    }
    // Peer's own code 22 for this trade: both sides completed, stop.
    bool peer_ack_seen(uint64_t trade_id, const uint8_t* prefix16) {
        if (!matches(trade_id, prefix16)) return false;
        peer_done = true;
        return true;
    }
};

// A durable packet (20/21/22) is accepted for the waiting side when
// it names the stored ticket and its combined hash matches, whatever
// round/session the sender has since moved to. Round and nonce are
// deliberately not part of the check.
inline bool durable_accepted(uint64_t packet_id, uint64_t stored_id,
                             bool combined_prefix_ok) {
    return stored_id && packet_id == stored_id && combined_prefix_ok;
}

// ---- Trade record pruning (pure selection; file IO in party_trade.inl) ----
// Every finished trade retires party11/ to party11_done_<id>/, which
// holds save-sized reserved/backup copies, so without pruning the
// runtime folder grows by megabytes per trade forever. Only the
// newest few done folders are worth keeping: the latest one's ticket
// lets a reopened menu re-adopt the trailing ack for a still-waiting
// peer. Aborted folders are diagnostics; keep fewer. The active
// party11/ ticket and its reserved backup are never selected here.
inline constexpr int kKeepDoneRecords = 3;
inline constexpr int kKeepAbortedRecords = 2;

enum class RecordKind { Other, Done, Aborted };

// Parse "party11_done_<digits>[_dup]" / "party11_aborted_<digits>".
// Anything else (party11 itself, party09 leftovers, user files) is
// Other and never pruned automatically.
inline RecordKind record_kind(const std::string& name, uint64_t* id_out) {
    struct Prefix { const char* text; RecordKind kind; };
    for (auto p : {Prefix{"party11_done_", RecordKind::Done},
                   Prefix{"party11_aborted_", RecordKind::Aborted}}) {
        size_t n = std::strlen(p.text);
        if (name.compare(0, n, p.text) != 0) continue;
        size_t i = n;
        uint64_t id = 0;
        if (i >= name.size() || name[i] < '0' || name[i] > '9')
            return RecordKind::Other;
        for (; i < name.size() && name[i] >= '0' && name[i] <= '9'; i++) {
            unsigned d = unsigned(name[i] - '0');
            if (id > (UINT64_MAX - d) / 10) return RecordKind::Other;
            id = id * 10 + d;
        }
        // Only the retire-collision suffix may follow the id.
        if (i != name.size() && name.compare(i, std::string::npos, "_dup") != 0)
            return RecordKind::Other;
        if (id_out) *id_out = id;
        return p.kind;
    }
    return RecordKind::Other;
}

struct RecordEntry {
    std::string name;
    int64_t mtime = 0; // seconds; ids are hashes, not chronological
    bool is_dir = false;
};

// Names of done/aborted folders beyond the keep limits, oldest first.
// protected_id (active ticket / trailing-ack trade) is always kept,
// even if it falls outside the newest few. Entries with unknown age
// (mtime 0) sort oldest; ties break by name so selection is stable.
inline std::vector<std::string> records_to_prune(
        const std::vector<RecordEntry>& entries, uint64_t protected_id,
        int keep_done = kKeepDoneRecords,
        int keep_aborted = kKeepAbortedRecords) {
    std::vector<std::string> out;
    for (auto kind : {RecordKind::Done, RecordKind::Aborted}) {
        int keep = kind == RecordKind::Done ? keep_done : keep_aborted;
        std::vector<const RecordEntry*> mine;
        for (const auto& e : entries) {
            uint64_t id = 0;
            if (!e.is_dir || record_kind(e.name, &id) != kind) continue;
            if (protected_id && id == protected_id) continue; // never
            mine.push_back(&e);
        }
        std::sort(mine.begin(), mine.end(),
                  [](const RecordEntry* a, const RecordEntry* b) {
                      if (a->mtime != b->mtime) return a->mtime > b->mtime;
                      return a->name > b->name;
                  });
        for (size_t i = size_t(keep < 0 ? 0 : keep); i < mine.size(); i++)
            out.push_back(mine[i]->name);
    }
    return out;
}

// Inside a kept done folder only the ticket is still useful (ack
// re-adoption). The save-sized reserved/backup copies, intent and
// markers have served their purpose once both saves completed.
// Unknown files are left alone.
inline bool done_record_junk_file(const std::string& name);

// Files inside the active party11/ folder that belong to a different
// (older) trade id: reserved_<id>.dat, backup_<id>.dat,
// intent11_<id>, <marker>_<id> and their .temp publish leftovers.
// Files for the active id, the ticket itself and legacy fixed-name
// markers are kept. Returns false when active_id is unknown, so a
// folder without a readable ticket is never touched.
inline bool active_record_stale_file(const std::string& name,
                                     uint64_t active_id) {
    if (!active_id || name == "ticket") return false;
    std::string base = name;
    if (base.size() > 5 &&
        base.compare(base.size() - 5, 5, ".temp") == 0)
        base.resize(base.size() - 5);
    if (base.size() > 4 &&
        base.compare(base.size() - 4, 4, ".dat") == 0)
        base.resize(base.size() - 4);
    size_t us = base.rfind('_');
    if (us == std::string::npos || us + 1 >= base.size()) return false;
    uint64_t id = 0;
    for (size_t i = us + 1; i < base.size(); i++) {
        if (base[i] < '0' || base[i] > '9') return false;
        unsigned d = unsigned(base[i] - '0');
        if (id > (UINT64_MAX - d) / 10) return false;
        id = id * 10 + d;
    }
    // Only known record file shapes, not arbitrary user files.
    std::string stem = base.substr(0, us);
    if (stem != "reserved" && stem != "backup" && stem != "intent11" &&
        stem != "live11" && stem != "applied" && stem != "ack" &&
        stem != "peer_recorded" && stem != "peer_applied")
        return false;
    return id != active_id;
}

inline bool done_record_junk_file(const std::string& name) {
    if (name == "ticket") return false;
    // Any known record file shape, whatever trade id it names, plus
    // legacy fixed-name markers and publish leftovers.
    if (active_record_stale_file(name, UINT64_MAX)) return true;
    return name == "live11" || name == "applied" || name == "ack" ||
           name == "peer_recorded" || name == "peer_applied" ||
           name == "ticket.temp";
}

} // namespace dcp::trade
