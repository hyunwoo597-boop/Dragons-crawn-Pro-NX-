// Format 11 trade session state, driven by pg::Link in party_exchange.inl.
// Included inside namespace dcp::online::pg after the put/get helpers.
//
// Packet layout (128-byte GiftBody): p[0]=9, p[3]=11, p[1]=code,
// room@4, nonce@12, remote nonce@20, trade id@28, payload@36.
// Codes: 16 header, 17 item, 18 signature, 19 confirm, 20 recorded,
// 21 applied, 22 ack, 23 abort, 24 cancel, 25 gold typing (sub 1/0).
struct TradeSession {
    enum Phase { Idle, Proposing, Recorded, Applied, Done, Failed } phase = Idle;
    bool capable = false;          // peer advertised format 11 in Hello
    uint32_t round = 0;
    // My proposal and where it comes from.
    Proposal mine{};
    Position my_pos[kMaxItems]{};
    uint32_t my_revision = 0;
    uint32_t seq = 0;
    bool my_signed = false;
    std::vector<uint8_t> my_sig;
    // Peer proposal assembly.
    Proposal peer{};
    bool peer_header = false, peer_complete = false, peer_signed = false;
    // PS4NX: why a fully received peer proposal is not usable: 0 none (or still arriving), 1 an item this build
    // refuses, 2 a developer signature that this build's key does not accept (another key, or a test build's).
    int peer_issue = 0;
    uint32_t peer_seq = 0;
    Hash peer_hash{};              // full hash, recomputed from assembly
    std::array<uint8_t,16> peer_hash_prefix{}; // as sent in the header
    uint8_t peer_got = 0;          // item bitmask received
    std::vector<uint8_t> peer_sig;
    ConfirmState confirm{};
    // Durable phase.
    Ticket11 ticket{};
    bool stored = false, applied = false, peer_recorded = false,
         peer_applied = false, ack = false;
    bool apply_started = false;  // edits queued into the game saver
    bool peer_aborted = false;   // peer failed to record; hold, don't apply
    bool abort_final = false;    // record retry exhausted; abort is final
    uint64_t record_since = 0, last_record_try = 0;
    int apply_tries = 0;
    std::string error;
    uint64_t phase_since = 0;
    // Finished trade's trailing ack (original id/combined/round).
    // Survives reset_round on purpose: the peer may still be waiting
    // for it while this side already shows 완료 or starts the next
    // trade. Cleared only when the peer's own ack proves it finished.
    TrailingAck trail;
    int trail_cycle = 0;
    int cycle = 0;
    int prop_cycle = 0;
    // Monotonic lock/confirm state counter, sent in code-19 packets so
    // the peer can tell a fresh unlock from a delayed pre-lock packet.
    // Never reset within a session; bumped whenever the bits change.
    uint64_t state_ctr = 0;
    int last_state_bits = 0;
    uint64_t last_send = 0;
    uint64_t peer_typing_until = 0, peer_typing_since = 0; // code 25
    int my_typing = -1;             // pending code 25 to send (1/0)
    Bytes reserved;

    void reset_round(bool next) {
        if (next) round++;
        phase = Idle; mine = Proposal{}; peer = Proposal{};
        peer_header = peer_complete = peer_signed = false;
        peer_got = 0; peer_sig.clear(); my_sig.clear(); my_signed = false;
        confirm.reset(); ticket = Ticket11{};
        stored = applied = peer_recorded = peer_applied = ack = false;
        apply_started = peer_aborted = abort_final = false;
        record_since = last_record_try = 0; apply_tries = 0;
        error.clear(); reserved.clear();
    }
    uint64_t trade_id(uint64_t room, uint64_t me, uint64_t other,
                      uint64_t my_nonce, uint64_t peer_nonce) const {
        std::array<uint8_t, 16 + 8 * 5> buf{};
        std::memcpy(buf.data(), "DCP-TRADE11-ID\0\0", 16);
        size_t n = 16;
        auto put64 = [&](uint64_t v) { for (int i = 0; i < 8; ++i) buf[n++] = uint8_t(v >> (8 * i)); };
        put64(room); put64(round);
        if (me < other) { put64(me); put64(my_nonce); put64(other); put64(peer_nonce); }
        else { put64(other); put64(peer_nonce); put64(me); put64(my_nonce); }
        auto h = net::sha256(buf.data(), n);
        uint64_t id = 0;
        for (int i = 0; i < 8; ++i) id |= uint64_t(h[i]) << (8 * i);
        return id ? id : 1;
    }
    Hash my_hash() const { return proposal_hash(mine); }
    bool peer_abnormal_ok(uint64_t room, uint64_t me, uint64_t other, uint64_t id) {
        if (!proposal_has_abnormal(peer)) { peer_signed = false; return true; }
        if (peer_sig.empty()) return false;
        auto msg = signature_message(room, other, me, id, peer_hash);
        peer_signed = trade_sig::verify(msg, peer_sig.data(), peer_sig.size());
        return peer_signed;
    }
    // Recompute peer completeness after header/item/sig arrivals.
    void peer_refresh(uint64_t room, uint64_t me, uint64_t other, uint64_t id) {
        peer_complete = false;
        peer_issue = 0;
        if (!peer_header) return;
        if (!proposal_assembled(peer, peer_got, peer_hash_prefix.data())) return;
        peer_hash = proposal_hash(peer);
        if (!proposal_basic_ok(peer, true)) { peer_issue = 1; return; }
        if (!peer_abnormal_ok(room, me, other, id)) {
            if (!peer_sig.empty()) peer_issue = 2; // an empty one may still be on its way
            return;
        }
        peer_complete = true;
        confirm.peer_proposal_seen(peer_seq, peer_hash);
    }
    Body packet(uint64_t room, uint64_t nonce, uint64_t remote, uint64_t id,
                uint8_t code, uint8_t sub = 0) const {
        Body p{}; p[0] = 9; p[3] = 11; p[1] = code; p[2] = sub;
        put(p, 4, room); put(p, 12, nonce); put(p, 20, remote); put(p, 28, id);
        return p;
    }
    // Code-19 lock/confirm state packet naming an exact hash pair.
    Body state_packet(uint64_t room, uint64_t nonce, uint64_t remote,
                      uint64_t id, int bits, const Hash& mine_h,
                      const Hash& peer_h) {
        Body p = packet(room, nonce, remote, id, 19, uint8_t(bits));
        put(p, 36, seq); put(p, 44, confirm.peer_seq);
        std::copy_n(mine_h.begin(), 16, p.begin() + 52);
        std::copy_n(peer_h.begin(), 16, p.begin() + 68);
        put(p, 84, round);
        if (bits != last_state_bits) { last_state_bits = bits; state_ctr++; }
        put(p, 92, state_ctr);
        return p;
    }
    // Peer came back with a new session nonce (menu closed/reopened).
    // Their state counter restarted, so our peer_ctr/pending must too,
    // or every fresh 제안/확인 packet is dropped as stale and the two
    // screens disagree (one side records, the other waits in W01).
    // A stored ticket is untouched: it resumes by ticket id/hash.
    void peer_session_reset() {
        if (stored) {
            confirm.peer_ctr = 0;
            confirm.pending = ConfirmState::Pending{};
            return;
        }
        confirm.peer_session_reset();
        peer_header = peer_complete = peer_signed = false;
        peer_got = 0; peer_sig.clear(); peer_hash = Hash{};
        peer_recorded = peer_applied = ack = false;
        if (phase == Proposing) phase = Idle;
    }
    Body trail_packet(uint64_t room, uint64_t nonce, uint64_t remote) const {
        Body p = packet(room, nonce, remote, trail.id, 22);
        std::copy_n(trail.combined.begin(), 16, p.begin() + 36);
        put(p, 52, trail.round);
        return p;
    }
    // One packet per call, cycling header -> items -> sig -> confirm/state.
    Body next_packet(uint64_t room, uint64_t me, uint64_t other,
                     uint64_t nonce, uint64_t remote) {
        // Completed side: keep sending the real ack (code 22, original
        // id/combined) until the peer's ack proves it also finished.
        // In Done it is every packet; once the next trade starts it is
        // interleaved so a still-waiting peer can converge without
        // blocking the repeat trade.
        if (phase == Done && trail.id)
            return trail_packet(room, nonce, remote);
        if (trail.pending() && !(stored && ticket.id == trail.id) &&
            (trail_cycle++ % 8) == 7)
            return trail_packet(room, nonce, remote);
        uint64_t id = trade_id(room, me, other, nonce, remote);
        if (my_typing >= 0) {
            int sub = my_typing; my_typing = -1;
            return packet(room, nonce, remote, id, 25, uint8_t(sub));
        }
        int total = 1 + mine.count + (my_sig.empty() ? 0 : 1);
        // Alternate proposal packets with the lock/confirm state packet
        // so agreement state retransmits every other send (~240 ms)
        // instead of once per proposal cycle.
        bool state_turn = (cycle++ % 2) == 1;
        int slot = state_turn ? total : (prop_cycle++ % total);
        if (phase == Failed && !abort_final && !stored) {
            // Still retrying to record: keep the peer in both-confirmed
            // state instead of aborting a trade they may have recorded.
            return state_packet(room, nonce, remote, id, 3, my_hash(),
                                confirm.peer_hash);
        }
        if (phase == Recorded || phase == Applied || phase == Failed) {
            // A stored ticket keeps its original id/hashes even if a
            // session nonce changed since recording; recomputing them
            // from the live session would make every recorded/applied
            // packet unrecognisable to the peer.
            uint64_t tid = stored ? ticket.id : id;
            if ((phase == Recorded || phase == Applied) && state_turn) {
                // Keep retransmitting 확인 state after recording. The
                // peer may have missed every confirm packet before we
                // recorded; without this they see their own confirm
                // checked, ours unchecked, and can never record (W01).
                return state_packet(room, nonce, remote, tid, 3,
                                    stored ? ticket.my_hash : my_hash(),
                                    stored ? ticket.peer_hash : confirm.peer_hash);
            }
            uint8_t code = phase == Failed && abort_final ? 23 :
                           durable_code(applied, peer_applied);
            Body p = packet(room, nonce, remote, tid, code);
            auto comb = stored ? ticket.combined
                               : combined_hash(room, me, my_hash(), other, peer_hash, id);
            std::copy_n(comb.begin(), 16, p.begin() + 36);
            put(p, 52, round);
            return p;
        }
        if (slot == 0) { // header
            Body p = packet(room, nonce, remote, id, 16);
            put(p, 36, seq); put(p, 44, round);
            p[52] = mine.count;
            p[53] = (proposal_has_abnormal(mine) ? 1 : 0) | (my_signed ? 2 : 0);
            for (int i = 0; i < 4; ++i) p[54 + i] = uint8_t(mine.gold >> (8 * i));
            auto h = my_hash();
            std::copy_n(h.begin(), 16, p.begin() + 58);
            return p;
        }
        if (slot >= 1 && slot <= mine.count) { // item
            int i = slot - 1;
            Body p = packet(room, nonce, remote, id, 17,
                            uint8_t(i | (mine.items[i].source << 2)));
            std::copy(mine.items[i].record.begin(), mine.items[i].record.end(),
                      p.begin() + 36);
            auto d = net::sha256(mine.items[i].record.data(), 84);
            std::copy_n(d.begin(), 8, p.begin() + 120);
            return p;
        }
        if (!my_sig.empty() && slot == 1 + mine.count) { // signature
            Body p = packet(room, nonce, remote, id, 18);
            p[36] = uint8_t(std::min<size_t>(my_sig.size(), 91));
            std::copy_n(my_sig.begin(), p[36], p.begin() + 37);
            return p;
        }
        // propose/confirm state (also the idle heartbeat for the round)
        // sub bit0 = 제안 locked, bit1 = 확인 confirmed
        int bits = (confirm.my_locked ? 1 : 0) | (confirm.my_confirm ? 2 : 0);
        return state_packet(room, nonce, remote, id, bits, my_hash(),
                            confirm.peer_hash);
    }
    void receive(const Body& b, uint64_t room, uint64_t me, uint64_t other,
                 uint64_t nonce, uint64_t remote, uint64_t now) {
        // Adopt a higher round while idle (peer advanced after an abort
        // or a finished trade while this side was closed/failed), else
        // trade ids never match again and proposals are silently lost.
        if (!stored && (phase == Idle ||
                        (phase == Proposing && !confirm.my_locked &&
                         !confirm.my_confirm))) {
            uint32_t r = b[1] == 16 ? uint32_t(get(b, 44)) :
                         b[1] == 19 ? uint32_t(get(b, 84)) :
                         b[1] >= 20 && b[1] <= 23 ? uint32_t(get(b, 52)) : round;
            if (r > round && r < round + 100) {
                // Peer advanced (finished trade / abort) while this
                // side was behind: resync instead of blocking the
                // repeat trade. My list is kept; agreement and peer
                // assembly were bound to the old trade id.
                round = r;
                peer_header = peer_complete = peer_signed = false;
                peer_got = 0; peer_sig.clear(); peer_hash = Hash{};
                confirm.reset();
                confirm.note_my_proposal(seq, my_hash());
            }
        }
        uint64_t id = trade_id(room, me, other, nonce, remote);
        // Trailing-ack traffic for a trade this side already finished.
        // Peer's code 22 for the same id/combined proves both sides
        // completed, so retransmission can stop. Peer's 20/21 means
        // they are still waiting: keep acking, ignore as current-round
        // traffic (their round/session may differ from ours by now).
        if (b[1] >= 20 && b[1] <= 22 && trail.matches(get(b, 28), b.data() + 36)) {
            if (b[1] == 22) trail.peer_done = true;
            return;
        }
        // Menu was closed/reopened after completion: the in-memory
        // trail is gone, but the retired ticket in party11_done_<id>
        // proves this side finished that exact trade. Re-adopt it so
        // the still-waiting peer gets its ack. No re-apply: history
        // folders are only created after both saves completed.
        if (b[1] >= 20 && b[1] <= 22 && get(b, 28) != id &&
            !(stored && get(b, 28) == ticket.id) && !trail.pending()) {
            Ticket11 done{};
            if (load11(done, history11(get(b, 28)) + "/") &&
                done.self == me && done.peer == other && done.room == room &&
                hash_prefix_matches(done.combined, b.data() + 36)) {
                trail.finish(done.id, done.combined, done.round);
                if (b[1] == 22) trail.peer_done = true;
                // This side finished done.round, so the next trade is
                // done.round+1 even if reopening lost the round count.
                if (!stored && round < done.round + 1) {
                    round = done.round + 1;
                    peer_header = peer_complete = peer_signed = false;
                    peer_got = 0; peer_sig.clear(); peer_hash = Hash{};
                    confirm.reset();
                    confirm.note_my_proposal(seq, my_hash());
                    if (phase == Proposing && mine.empty()) phase = Idle;
                }
                return;
            }
        }
        if (get(b, 28) != id) {
            // Durable-phase packets keep the ticket's original id even
            // if a session nonce changed after recording. Accept them
            // when they name our stored ticket, or when their combined
            // hash proves they are about the exact proposal pair (and
            // trade id inside the hash) currently on screen.
            bool durable = b[1] >= 20 && b[1] <= 23;
            bool ours = stored && get(b, 28) == ticket.id;
            if (!durable || (!ours && b[1] == 23)) return;
            if (!ours) {
                Hash comb = combined_hash(room, me, my_hash(), other,
                                          peer_hash, get(b, 28));
                if (!peer_complete ||
                    !std::equal(comb.begin(), comb.begin() + 16, b.begin() + 36))
                    return;
                id = get(b, 28);
            }
        }
        // Peer traffic proves the keyboard closed, except packets
        // already in flight when code 25 was sent: those can arrive
        // just after it and must not cancel the typing state.
        if (b[1] != 25 && now - peer_typing_since > 2000)
            peer_typing_until = 0;
        switch (b[1]) {
        case 25: { // peer gold keyboard open/closed
            peer_typing_until = b[2] ? now + kPeerTypingMs : 0;
            peer_typing_since = b[2] ? now : 0;
            break;
        }
        case 16: { // peer header
            if (phase != Idle && phase != Proposing) return;
            uint32_t r = uint32_t(get(b, 44));
            if (r != round) return;
            uint32_t s = uint32_t(get(b, 36));
            uint8_t count = b[52];
            if (count > kMaxItems) return;
            uint32_t gold = 0;
            for (int i = 0; i < 4; ++i) gold |= uint32_t(b[54 + i]) << (8 * i);
            if (gold > kGoldCap) return;
            std::array<uint8_t,16> h{};
            std::copy_n(b.begin() + 58, 16, h.begin());
            if (peer_header && h == peer_hash_prefix) {
                // Identical content re-sent (any seq): keep the
                // assembled items and the agreement. Resetting the
                // assembly here briefly emptied the peer proposal
                // while locks/confirms stayed set.
                peer_seq = s;
                return;
            }
            peer = Proposal{}; peer.count = count; peer.gold = gold;
            peer_seq = s; peer_hash_prefix = h; peer_hash = Hash{};
            peer_got = 0; peer_sig.clear(); peer_signed = false;
            peer_header = true; peer_complete = false;
            if (phase == Idle) { phase = Proposing; phase_since = now; }
            peer_refresh(room, me, other, id);
            break;
        }
        case 17: { // peer item
            if (!peer_header || (phase != Idle && phase != Proposing)) return;
            int i = b[2] & 3, source = (b[2] >> 2) & 7;
            if (i >= peer.count || source > 6) return;
            Cell item{}; std::copy_n(b.begin() + 36, 84, item.begin());
            auto d = net::sha256(item.data(), 84);
            if (!std::equal(d.begin(), d.begin() + 8, b.begin() + 120)) return;
            peer.items[i] = {normalized(item), uint8_t(source)};
            peer_got |= uint8_t(1u << i);
            peer_refresh(room, me, other, id);
            break;
        }
        case 18: { // peer signature
            size_t len = b[36];
            if (len < 8 || len > 91) return;
            peer_sig.assign(b.begin() + 37, b.begin() + 37 + len);
            peer_refresh(room, me, other, id);
            break;
        }
        case 19: { // peer propose/confirm state
            if (uint32_t(get(b, 84)) != round) return;
            bool locked = b[2] & 1, confirmed = b[2] & 2;
            uint64_t ctr = get(b, 92);
            // Exact hash pair it names; if our view has not caught up
            // (proposal still assembling, my list just changed), the
            // state is held pending inside ConfirmState and applied
            // when the pair becomes current. Mismatched packets never
            // clear an existing lock.
            confirm.peer_state_seen_prefix(b.data() + 52, b.data() + 68,
                                           locked, confirmed, ctr);
            break;
        }
        case 20: case 21: case 22: { // recorded / applied / ack
            // Remember peer progress even before our own record lands;
            // dropping it here left one side waiting forever.
            Hash comb = stored ? ticket.combined
                               : combined_hash(room, me, my_hash(), other,
                                               peer_hash, id);
            bool comb_ok = std::equal(comb.begin(), comb.begin() + 16,
                                      b.begin() + 36);
            // Waiting side: accept by ticket id + combined hash even
            // if the sender already advanced round or reopened the
            // menu (new nonce/counter). No rollback, no re-apply.
            if (stored ? !durable_accepted(get(b, 28), ticket.id, comb_ok)
                       : !comb_ok)
                return;
            // Recording proves the peer locked+confirmed this exact
            // pair (they only record after seeing both confirms), so
            // count it as their confirm even if every code-19 confirm
            // packet was lost or dropped as stale.
            if (!stored && peer_complete) {
                confirm.peer_hash = peer_hash;
                confirm.have_peer = true;
                confirm.peer_recorded_seen();
                confirm.apply_pending();
            }
            if (b[1] == 20) peer_recorded = true;
            if (b[1] == 21) { peer_recorded = true; peer_applied = true; }
            if (b[1] == 22) { peer_recorded = true; peer_applied = true; ack = true; }
            break;
        }
        case 23: { // abort: converge without losing/duplicating items
            switch (abort_action(stored, applied, apply_started)) {
            case AbortAction::Ignore:
                break; // our apply is already in the saver; finish it
            case AbortAction::HoldStored:
                // We recorded, peer did not. Never delete the ticket or
                // apply one-sided: hold with the record preserved.
                peer_aborted = true;
                error = "A01 상대 기록 실패 · 내 기록 보존 보류 · B로 닫고 양쪽 상태 확인";
                break;
            case AbortAction::ResetIdle: {
                if (exists(base11() + "ticket")) {
                    auto dir = base11(); dir.pop_back();
                    rename(dir.c_str(),
                           (std::string(nx_platform_root()) + "/party11_aborted_" +
                            std::to_string(id)).c_str());
                }
                reset_round(true);
                prune11(); // keep only the newest few aborted records
                error = "상대가 거래를 중단했어요. 아이템은 이동하지 않았어요.";
                break;
            }
            }
            break;
        }
        default: break;
        }
    }
};
