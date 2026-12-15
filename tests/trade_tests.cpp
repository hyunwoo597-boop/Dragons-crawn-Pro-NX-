// Host tests for format-11 trade core logic + developer signature.
// Build (from ~/workspace/dragons-crown-trade):
//   g++ -std=c++20 -I gift-source/DQP-NX_15.1_gift_test_source/src \
//       -I gift-source/DQP-NX_15.1_gift_test_source/launcher \
//       -I rootfs/opt/devkitpro/portlibs/switch/include \
//       tests/trade_tests.cpp \
//       gift-source/DQP-NX_15.1_gift_test_source/src/net/crypto.cpp \
//       -lmbedcrypto -o /tmp/trade_tests
// Run: /tmp/trade_tests test-keys/dev_trade_key.pem
#include "trade_core.h"
#include "trade_sig.h"
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <string>
#include <cstring>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

using namespace dcp::trade;

// Minimal record Inspect() accepts as Unworn (id 187, bit29 only;
// bit31 starter gear is hard-blocked).
static Cell good_record(bool bit31 = false, float strength = -1) {
    Cell p{};
    for (int i = 0; i < 8; ++i) { p[8*i] = 0xff; p[8*i+1] = 0xff; }
    auto put32 = [&](int off, uint32_t v) {
        p[off] = v; p[off+1] = v >> 8; p[off+2] = v >> 16; p[off+3] = v >> 24;
    };
    put32(64, 0x20000000u | 187u | (bit31 ? 0x80000000u : 0u) |
          (strength >= 0 || strength == -2 ? (1u << 25) : 0u));
    if (strength >= 0 || strength == -2) {
        p[0] = 0x21; p[1] = 0; // known option id 33
        float v = strength == -2 ? -5.f : strength;
        uint32_t bits; std::memcpy(&bits, &v, 4); put32(4, bits);
    }
    put32(68, 100); put32(72, 200);
    p[77] = 1; p[78] = 9; p[82] = 255; p[83] = 0;
    return p;
}
static Proposal make_proposal(int count, uint32_t gold, bool bit31 = false,
                              float strength = -1) {
    Proposal p; p.count = uint8_t(count); p.gold = gold;
    for (int i = 0; i < count; ++i) p.items[i] = {good_record(bit31, strength), 6};
    return p;
}

// Simulate both sides confirming proposals A (mine) and B (peer), then a
// change on one side. Returns true when the flow behaves.
static bool confirm_flow(const Proposal& a, const Proposal& b) {
    ConfirmState me, peer;
    auto ha = proposal_hash(a), hb = proposal_hash(b);
    me.my_proposal_changed(1, ha);
    peer.my_proposal_changed(1, hb);
    // Exchange proposals.
    me.peer_proposal_seen(1, hb);
    peer.peer_proposal_seen(1, ha);
    // 확인 is gated: neither side can confirm before both 제안 locks.
    if (me.set_my_confirm(true) || peer.set_my_confirm(true)) return false;
    me.set_my_locked(true);
    if (me.set_my_confirm(true)) return false; // peer not locked yet
    peer.set_my_locked(true);
    if (!me.peer_state_seen(1, hb, 1, ha, true, false)) return false;
    if (!peer.peer_state_seen(1, ha, 1, hb, true, false)) return false;
    if (!me.both_locked() || !peer.both_locked()) return false;
    if (!me.set_my_confirm(true) || !peer.set_my_confirm(true)) return false;
    // Exchange confirmations (each names the pair it saw).
    if (!me.peer_state_seen(1, hb, 1, ha, true, true)) return false;
    if (!peer.peer_state_seen(1, ha, 1, hb, true, true)) return false;
    if (!me.both_confirmed() || !peer.both_confirmed()) return false;
    // I change my proposal: both confirmations must drop on my side, and
    // the peer drops theirs when the new proposal arrives.
    auto a2 = a; a2.gold += 100;
    auto ha2 = proposal_hash(a2);
    me.my_proposal_changed(2, ha2);
    if (me.both_confirmed() || me.my_locked || me.peer_locked ||
        me.my_confirm || me.peer_confirm) return false;
    // A stale lock/confirm for the old pair must not count.
    if (me.peer_state_seen(1, hb, 1, ha, true, true)) return false;
    if (me.peer_locked || me.peer_confirm) return false;
    // The peer drops both locks/confirms when the new list arrives.
    peer.peer_proposal_seen(2, ha2);
    if (peer.my_locked || peer.peer_locked ||
        peer.my_confirm || peer.peer_confirm) return false;
    if (peer.set_my_confirm(true)) return false; // must 제안 again first
    return true;
}

int main(int argc, char** argv) {
    // Proposal validation.
    CHECK(proposal_basic_ok(make_proposal(0, 0), false));
    CHECK(proposal_basic_ok(make_proposal(3, 1000), false));
    CHECK(!proposal_basic_ok(make_proposal(4, 0), false));
    CHECK(!proposal_basic_ok(make_proposal(1, kGoldCap + 1), false));
    // Bit31 starter gear is hard-blocked: unsigned AND signed
    // proposals containing it are rejected; it is not merely abnormal.
    CHECK(!proposal_basic_ok(make_proposal(1, 0, true), false));
    CHECK(!proposal_basic_ok(make_proposal(1, 0, true), true));
    CHECK(!proposal_has_abnormal(make_proposal(1, 0, true)));
    CHECK(proposal_basic_ok(make_proposal(1, 0, false), false));
    // Abnormal criteria (trade14): strength >200 / negative /
    // non-integer, duplicate option ID, green+purple >2,
    // yellow+green+purple >3. Blocked unsigned (both directions use
    // the same proposal_basic_ok), allowed when signed.
    CHECK(proposal_basic_ok(make_proposal(1, 0, false, 150.f), false));
    CHECK(proposal_basic_ok(make_proposal(1, 0, false, 200.f), false));
    CHECK(!proposal_basic_ok(make_proposal(1, 0, false, 201.f), false));
    CHECK(proposal_basic_ok(make_proposal(1, 0, false, 201.f), true));
    CHECK(!proposal_basic_ok(make_proposal(1, 0, false, 100.5f), false));
    CHECK(!proposal_basic_ok(make_proposal(1, 0, false, -2), false)); // -5
    CHECK(proposal_has_abnormal(make_proposal(1, 0, false, 201.f)));
    CHECK(!proposal_has_abnormal(make_proposal(1, 0, false, 200.f)));
    {
        // Duplicate / colored-count items via direct record edits.
        auto with_ids = [](std::initializer_list<unsigned> ids,
                           unsigned level = 99) {
            Proposal p; p.count = 1; p.gold = 0;
            Cell c = good_record();
            c[78] = level - 1;
            auto put32 = [&](int off, uint32_t v) {
                c[off] = v; c[off+1] = v >> 8; c[off+2] = v >> 16; c[off+3] = v >> 24;
            };
            put32(64, 0x20000000u | 187u | (unsigned(ids.size()) << 25));
            unsigned i = 0;
            for (unsigned id : ids) {
                c[8*i] = id; c[8*i+1] = id >> 8;
                float v = 50.f; uint32_t bits; std::memcpy(&bits, &v, 4);
                put32(8*i+4, bits);
                ++i;
            }
            p.items[0] = {c, 6};
            return p;
        };
        CHECK(!proposal_basic_ok(with_ids({0x21, 0x21}), false)); // duplicate
        CHECK(proposal_basic_ok(with_ids({0x21, 0x21}), true));
        // yellow 117-120, green 533-535, purple 645-647
        CHECK(proposal_basic_ok(with_ids({533, 645}), false));        // gp=2
        CHECK(!proposal_basic_ok(with_ids({533, 534, 645}), false));  // gp=3
        CHECK(proposal_basic_ok(with_ids({533, 534, 645}), true));
        CHECK(proposal_basic_ok(with_ids({117, 118, 119}), false));   // colored=3
        CHECK(!proposal_basic_ok(with_ids({117, 118, 119, 120}), false)); // colored=4
        CHECK(proposal_basic_ok(with_ids({117, 118, 119, 120}), true));
        // Colored-option level gates (trade16): unsigned blocked,
        // signed allowed; boundaries pass unsigned.
        CHECK(proposal_basic_ok(with_ids({645}, 99), false));  // purple Lv99
        CHECK(!proposal_basic_ok(with_ids({645}, 98), false));
        CHECK(proposal_basic_ok(with_ids({645}, 98), true));
        CHECK(proposal_basic_ok(with_ids({533}, 99), false));  // green Lv99
        CHECK(!proposal_basic_ok(with_ids({533}, 98), false));
        CHECK(proposal_basic_ok(with_ids({583}, 99), false));  // elite yellow
        CHECK(!proposal_basic_ok(with_ids({583}, 98), false));
        CHECK(proposal_basic_ok(with_ids({583}, 98), true));
        CHECK(proposal_basic_ok(with_ids({117}, 30), false));  // normal yellow
        CHECK(!proposal_basic_ok(with_ids({117}, 29), false));
        CHECK(proposal_basic_ok(with_ids({117}, 29), true));
        CHECK(proposal_basic_ok(with_ids({0}, 1), false));     // white Lv1
    }
    {
        auto p = make_proposal(1, 0);
        p.items[0].source = 7;
        CHECK(!proposal_basic_ok(p, false));
        p.items[0].source = 1; // id 187 is class 0 gear, not class 1
        CHECK(!proposal_basic_ok(p, false));
        p.items[0].source = 0;
        CHECK(proposal_basic_ok(p, false));
    }
    {
        auto p = make_proposal(1, 0);
        p.items[0].record[82] = 0; // S82 still blocked even when signed
        CHECK(!proposal_basic_ok(p, true));
    }
    // Gold bounds.
    CHECK(gold_ok(1000, 1000, 0));
    CHECK(!gold_ok(1000, 1001, 0));
    CHECK(gold_ok(kGoldCap, 0, 0));
    CHECK(!gold_ok(kGoldCap, 0, 1));
    CHECK(gold_ok(kGoldCap, 500, 500));
    // Hashes: stable, sensitive, order-independent combined hash.
    auto a = make_proposal(2, 500), b = make_proposal(1, 0);
    CHECK(proposal_hash(a) == proposal_hash(a));
    auto a_gold = a; a_gold.gold = 501;
    CHECK(proposal_hash(a) != proposal_hash(a_gold));
    auto c1 = combined_hash(42, 100, proposal_hash(a), 200, proposal_hash(b), 777);
    auto c2 = combined_hash(42, 200, proposal_hash(b), 100, proposal_hash(a), 777);
    CHECK(c1 == c2);
    CHECK(c1 != combined_hash(43, 100, proposal_hash(a), 200, proposal_hash(b), 777));
    CHECK(c1 != combined_hash(42, 100, proposal_hash(a), 200, proposal_hash(b), 778));
    // Confirm flows: 0v1, 0v3, 1v3, 3v3, gold-only.
    CHECK(confirm_flow(make_proposal(0, 0), make_proposal(1, 0)));
    CHECK(confirm_flow(make_proposal(0, 0), make_proposal(3, 0)));
    CHECK(confirm_flow(make_proposal(1, 0), make_proposal(3, 0)));
    CHECK(confirm_flow(make_proposal(3, 100), make_proposal(3, 200)));
    CHECK(confirm_flow(make_proposal(0, 5000), make_proposal(0, 0)));
    // Item proposal registration: toggle adds/removes, caps at 3.
    {
        Selection sel;
        CHECK(sel.toggle(101) == 1 && sel.count == 1 && sel.contains(101));
        CHECK(sel.toggle(202) == 1 && sel.toggle(303) == 1 && sel.count == 3);
        CHECK(sel.toggle(404) == 0 && sel.count == 3); // full
        CHECK(sel.toggle(202) == -1 && sel.count == 2 && !sel.contains(202));
        CHECK(sel.toggle(404) == 1 && sel.count == 3);
        sel.clear();
        CHECK(sel.count == 0 && !sel.contains(101));
    }
    // Gold-only peer proposal assembly: header prefix + no item packets
    // must count as complete (trade1 compared 16-byte prefix to the
    // full 32-byte hash, so it never completed).
    {
        auto gold_only = make_proposal(0, 5000);
        auto full = proposal_hash(gold_only);
        CHECK(hash_prefix_matches(full, full.data()));
        CHECK(proposal_assembled(gold_only, 0, full.data()));
        auto wrong = full; wrong[0] ^= 1;
        CHECK(!proposal_assembled(gold_only, 0, wrong.data()));
        auto with_items = make_proposal(2, 0);
        auto hf = proposal_hash(with_items);
        CHECK(!proposal_assembled(with_items, 0x1, hf.data())); // 1 of 2
        CHECK(proposal_assembled(with_items, 0x3, hf.data()));
    }
    // Both empty must be rejected by the caller rule (empty && empty).
    CHECK(make_proposal(0, 0).empty() && make_proposal(0, 0).empty());
    CHECK(!make_proposal(0, 1).empty());

    // --- Lock synchronisation robustness (trade3) ---
    {
        auto pa = make_proposal(2, 500), pb = make_proposal(1, 300);
        auto ha = proposal_hash(pa), hb = proposal_hash(pb);
        // Hash equality sender vs receiver: receiver rebuilds the
        // proposal from wire items (records re-normalised) + gold.
        Proposal wire; wire.count = pa.count; wire.gold = pa.gold;
        for (int i = 0; i < pa.count; ++i)
            wire.items[i] = {normalized(pa.items[i].record), pa.items[i].source};
        CHECK(proposal_hash(wire) == ha);
        // Lock arrives BEFORE the peer proposal finishes assembling:
        // held pending, applied when assembly completes.
        ConfirmState me;
        me.my_proposal_changed(1, ha);
        CHECK(!me.peer_state_seen(1, hb, 1, ha, true, false, 1));
        CHECK(!me.peer_locked);
        me.peer_proposal_seen(1, hb); // assembly completes
        CHECK(me.peer_locked);
        // Delayed pre-lock "unlocked" packet (older counter) must not
        // clear the lock; duplicate retransmit is ignored too.
        ConfirmState me2;
        me2.my_proposal_changed(1, ha);
        me2.peer_proposal_seen(1, hb);
        CHECK(me2.peer_state_seen(1, hb, 1, ha, true, false, 5));
        CHECK(me2.peer_locked);
        CHECK(!me2.peer_state_seen(1, hb, 1, ha, false, false, 3)); // stale
        CHECK(me2.peer_locked);
        CHECK(!me2.peer_state_seen(1, hb, 1, ha, true, false, 5)); // dup
        CHECK(me2.peer_locked);
        CHECK(me2.peer_state_seen(1, hb, 1, ha, false, false, 6)); // unlock
        CHECK(!me2.peer_locked);
        // Packet loss: lock packet lost, retransmit (same counter,
        // sent again by the cycle) still registers on a fresh state.
        ConfirmState me3;
        me3.my_proposal_changed(1, ha);
        me3.peer_proposal_seen(1, hb);
        CHECK(me3.peer_state_seen(1, hb, 1, ha, true, true, 7));
        CHECK(me3.peer_locked && me3.peer_confirm);
        // Lock naming my previous seq but identical content (re-sent
        // list) still counts: hash pair is what matters.
        ConfirmState me4;
        me4.my_proposal_changed(3, ha);
        me4.peer_proposal_seen(2, hb);
        CHECK(me4.peer_state_seen(1, hb, 1, ha, true, false, 1));
        CHECK(me4.peer_locked);
        // Same peer content under a new seq keeps locks; changed
        // content resets both sides.
        me4.set_my_locked(true);
        CHECK(!me4.peer_proposal_seen(3, hb));
        CHECK(me4.my_locked && me4.peer_locked);
        auto pb2 = pb; pb2.gold += 1;
        CHECK(me4.peer_proposal_seen(4, proposal_hash(pb2)));
        CHECK(!me4.my_locked && !me4.peer_locked);
        // Pending lock for a pair that never becomes current (peer
        // changed list meanwhile) never applies.
        ConfirmState me5;
        me5.my_proposal_changed(1, ha);
        CHECK(!me5.peer_state_seen(1, hb, 1, ha, true, false, 1));
        me5.peer_proposal_seen(2, proposal_hash(pb2));
        CHECK(!me5.peer_locked);
        // Pending unlock supersedes pending lock by counter.
        ConfirmState me6;
        me6.my_proposal_changed(1, ha);
        CHECK(!me6.peer_state_seen(1, hb, 1, ha, true, false, 1));
        CHECK(!me6.peer_state_seen(1, hb, 1, ha, false, false, 2));
        me6.peer_proposal_seen(1, hb);
        CHECK(!me6.peer_locked);
    }
    // --- Confirm synchronisation / W01 deadlock (trade6) ---
    {
        auto pa = make_proposal(2, 500), pb = make_proposal(1, 300);
        auto ha = proposal_hash(pa), hb = proposal_hash(pb);
        // Both confirm, but every confirm packet from A to B is lost:
        // A records, B only sees its own confirm. A's recorded signal
        // (combined hash matched by the caller) proves A's confirm,
        // so B can record too instead of waiting in W01 forever.
        ConfirmState a_side, b_side;
        a_side.my_proposal_changed(1, ha); a_side.peer_proposal_seen(1, hb);
        b_side.my_proposal_changed(1, hb); b_side.peer_proposal_seen(1, ha);
        a_side.set_my_locked(true); b_side.set_my_locked(true);
        CHECK(a_side.peer_state_seen(1, hb, 1, ha, true, false, 1));
        CHECK(b_side.peer_state_seen(1, ha, 1, hb, true, false, 1));
        CHECK(a_side.set_my_confirm(true) && b_side.set_my_confirm(true));
        // B's confirm reaches A; A's confirm never reaches B.
        CHECK(a_side.peer_state_seen(1, hb, 1, ha, true, true, 2));
        CHECK(a_side.both_confirmed());
        CHECK(!b_side.both_confirmed() && b_side.my_confirm &&
              !b_side.peer_confirm);
        b_side.peer_recorded_seen(); // code-20 with matching combined
        CHECK(b_side.peer_locked && b_side.peer_confirm);
        CHECK(b_side.both_confirmed());
        // Recorded signal before the peer proposal is known proves
        // nothing about the current pair.
        ConfirmState early;
        early.my_proposal_changed(1, hb);
        early.peer_recorded_seen();
        CHECK(!early.peer_confirm);
        // Identical peer proposal retransmitted under a new seq after
        // both confirmed must not clear either confirm.
        CHECK(!b_side.peer_proposal_seen(9, ha));
        CHECK(b_side.both_confirmed());
        // A delayed pre-confirm packet (older counter) must not clear
        // the peer confirm either.
        CHECK(!b_side.peer_state_seen(1, ha, 1, hb, true, false, 1));
        CHECK(b_side.peer_confirm);
        // Confirm packet arriving before assembly completes is held
        // pending and applied when the proposal lands.
        ConfirmState pend;
        pend.my_proposal_changed(1, hb);
        CHECK(!pend.peer_state_seen(1, ha, 1, hb, true, true, 4));
        pend.peer_proposal_seen(1, ha);
        CHECK(pend.peer_locked && pend.peer_confirm);
        // Peer session restart: their counter restarts at 1. Without a
        // reset the fresh packets are dropped as stale (asymmetric
        // confirm display); after peer_session_reset they register.
        ConfirmState sess;
        sess.my_proposal_changed(1, hb);
        sess.peer_proposal_seen(1, ha);
        CHECK(sess.peer_state_seen(1, ha, 1, hb, true, true, 10));
        CHECK(sess.peer_confirm);
        CHECK(!sess.peer_state_seen(1, ha, 1, hb, true, true, 1)); // stale
        sess.peer_session_reset();
        CHECK(!sess.peer_locked && !sess.peer_confirm && !sess.have_peer);
        sess.peer_proposal_seen(1, ha); // re-seen under the new session
        CHECK(sess.peer_state_seen(1, ha, 1, hb, true, false, 1));
        CHECK(sess.peer_locked && !sess.peer_confirm);
        CHECK(sess.peer_state_seen(1, ha, 1, hb, true, true, 2));
        CHECK(sess.peer_confirm);
        // List freeze after confirming.
        CHECK(proposal_change_allowed(false, false));
        CHECK(proposal_change_allowed(true, true));
        CHECK(!proposal_change_allowed(true, false));
    }
    // --- Ack/done convergence (trade7) ---
    {
        auto pa = make_proposal(2, 500), pb = make_proposal(1, 300);
        auto comb = combined_hash(42, 100, proposal_hash(pa),
                                  200, proposal_hash(pb), 777);
        // Progress codes: recorded -> applied -> ack.
        CHECK(durable_code(false, false) == 20);
        CHECK(durable_code(true, false) == 21);
        CHECK(durable_code(true, true) == 22);
        // First side completes and keeps acking with the ORIGINAL
        // id/combined (trade6 recomputed from empty proposals after
        // reset, so the waiting side rejected every trailing packet).
        TrailingAck trail;
        trail.finish(777, comb, 5);
        CHECK(trail.pending() && trail.id == 777 && trail.round == 5);
        CHECK(trail.matches(777, comb.data()));
        auto empty_comb = combined_hash(42, 100, proposal_hash(make_proposal(0, 0)),
                                        200, proposal_hash(make_proposal(0, 0)), 777);
        CHECK(!trail.matches(777, empty_comb.data())); // trade6 bogus ack
        CHECK(!trail.matches(778, comb.data()));
        // Ack loss + retransmit: waiting side accepts by ticket id +
        // combined regardless of sender round/session; wrong combined
        // or wrong id never completes it.
        CHECK(durable_accepted(777, 777, true));
        CHECK(!durable_accepted(777, 777, false));
        CHECK(!durable_accepted(778, 777, true));
        CHECK(!durable_accepted(777, 0, true));
        // Peer still waiting (its 20/21) does not stop retransmission;
        // only peer's own 22 for the same trade does.
        CHECK(trail.pending());
        CHECK(!trail.peer_ack_seen(778, comb.data()) && trail.pending());
        CHECK(!trail.peer_ack_seen(777, empty_comb.data()) && trail.pending());
        CHECK(trail.peer_ack_seen(777, comb.data()));
        CHECK(!trail.pending());
        // Menu reopen after completion: trail re-adopted from the
        // history ticket identity, acking resumes for the same trade.
        TrailingAck reopened;
        reopened.finish(777, comb, 5); // from party11_done_777 ticket
        CHECK(reopened.pending() && reopened.matches(777, comb.data()));
        // Repeat trade after asymmetric completion: a newer finish
        // replaces the trail; the old id no longer matches.
        auto comb2 = combined_hash(42, 100, proposal_hash(pb),
                                   200, proposal_hash(pa), 888);
        reopened.finish(888, comb2, 6);
        CHECK(reopened.pending() && reopened.round == 6);
        CHECK(!reopened.matches(777, comb.data()));
        CHECK(reopened.matches(888, comb2.data()));
    }
    // Signature: sign with the test key, verify, tamper, wrong context.
    if (argc > 1) {
        std::ifstream in(argv[1], std::ios::binary);
        std::string key((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
        CHECK(!key.empty());
        auto prop = make_proposal(1, 0, false, 201.f); // abnormal, signed
        auto msg = signature_message(42, 100, 200, 777, proposal_hash(prop));
        auto sig = dcp::trade_sig::sign(
            msg, reinterpret_cast<const uint8_t*>(key.data()), key.size());
        CHECK(!sig.empty() && sig.size() <= 80);
        CHECK(dcp::trade_sig::verify(msg, sig.data(), sig.size()));
        auto bad = sig; bad[bad.size() / 2] ^= 1;
        CHECK(!dcp::trade_sig::verify(msg, bad.data(), bad.size()));
        auto other = signature_message(42, 100, 200, 778, proposal_hash(prop));
        CHECK(!dcp::trade_sig::verify(other, sig.data(), sig.size()));
        auto other_peer = signature_message(42, 100, 201, 777, proposal_hash(prop));
        CHECK(!dcp::trade_sig::verify(other_peer, sig.data(), sig.size()));
    } else {
        std::printf("SKIP signature tests (no key path given)\n");
    }
    // Post-confirm convergence: abort handling + record retry window.
    CHECK(abort_action(false,false,false)==AbortAction::ResetIdle);
    CHECK(abort_action(true,false,false)==AbortAction::HoldStored);
    CHECK(abort_action(true,true,false)==AbortAction::Ignore);
    CHECK(abort_action(true,false,true)==AbortAction::Ignore);
    CHECK(abort_action(false,false,true)==AbortAction::Ignore);
    CHECK(!record_retry_expired(0,100000));
    CHECK(!record_retry_expired(1000,1000+kRecordRetryMs-1));
    CHECK(record_retry_expired(1000,1000+kRecordRetryMs));
    // Gold keyboard: typing announcement suppresses the member-count
    // warning while fresh; grace covers a lost announcement; a third
    // member or an expired announcement warns as before.
    CHECK(peer_typing_active(1000+kPeerTypingMs,1000));
    CHECK(!peer_typing_active(1000+kPeerTypingMs,1000+kPeerTypingMs));
    CHECK(!peer_typing_active(0,1000));
    CHECK(member_warning_suppressed(1,1000+kPeerTypingMs,0,5000));
    CHECK(member_warning_suppressed(1,0,1000,1000+kMemberGraceMs-1));
    CHECK(!member_warning_suppressed(1,0,1000,1000+kMemberGraceMs));
    CHECK(!member_warning_suppressed(1,0,0,5000));
    CHECK(!member_warning_suppressed(3,1000+kPeerTypingMs,1000,5000));
    // Record pruning: newest done/aborted kept, rest selected;
    // active/protected and unrelated entries never selected.
    {
        uint64_t id = 0;
        CHECK(record_kind("party11_done_123", &id) == RecordKind::Done && id == 123);
        CHECK(record_kind("party11_done_123_dup", &id) == RecordKind::Done && id == 123);
        CHECK(record_kind("party11_aborted_9", &id) == RecordKind::Aborted && id == 9);
        CHECK(record_kind("party11", &id) == RecordKind::Other);
        CHECK(record_kind("party09_done_1", &id) == RecordKind::Other);
        CHECK(record_kind("party11_done_", &id) == RecordKind::Other);
        CHECK(record_kind("party11_done_12x", &id) == RecordKind::Other);
        CHECK(record_kind("party11_done_99999999999999999999", &id) == RecordKind::Other);
        std::vector<RecordEntry> entries = {
            {"party11_done_1", 100, true}, {"party11_done_2", 200, true},
            {"party11_done_3", 300, true}, {"party11_done_4", 400, true},
            {"party11_done_5", 500, true},
            {"party11_aborted_1", 100, true}, {"party11_aborted_2", 200, true},
            {"party11_aborted_3", 300, true},
            {"party11", 999, true},              // active folder
            {"party09", 1, true},                // legacy, untouched
            {"party11_done_6", 600, false},      // not a directory
            {"user_file.txt", 1, false},
        };
        auto prune = records_to_prune(entries, 0);
        // Keep done 5,4,3 and aborted 3,2; prune the older ones.
        CHECK(prune.size() == 3);
        CHECK(std::find(prune.begin(), prune.end(), "party11_done_1") != prune.end());
        CHECK(std::find(prune.begin(), prune.end(), "party11_done_2") != prune.end());
        CHECK(std::find(prune.begin(), prune.end(), "party11_aborted_1") != prune.end());
        // Protected (active/trailing-ack) record survives even when old.
        auto prune2 = records_to_prune(entries, 1);
        CHECK(std::find(prune2.begin(), prune2.end(), "party11_done_1") == prune2.end());
        // Same id in aborted is protected too; only done_2 remains.
        CHECK(prune2.size() == 1 && prune2[0] == "party11_done_2");
        // Few records: nothing pruned (only beyond keep-limit).
        std::vector<RecordEntry> few = {{"party11_done_1", 100, true},
                                        {"party11_aborted_1", 100, true}};
        CHECK(records_to_prune(few, 0).empty());
        CHECK(records_to_prune({}, 0).empty());
        // Done-folder slimming: ticket kept, save-sized copies junk,
        // unknown files left alone.
        CHECK(!done_record_junk_file("ticket"));
        CHECK(done_record_junk_file("reserved_123.dat"));
        CHECK(done_record_junk_file("backup_123.dat"));
        CHECK(done_record_junk_file("intent11_123"));
        CHECK(done_record_junk_file("ack_123"));
        CHECK(done_record_junk_file("applied"));
        CHECK(!done_record_junk_file("my_notes.txt"));
        // Active folder: only other-trade record files are stale.
        CHECK(active_record_stale_file("reserved_111.dat", 222));
        CHECK(!active_record_stale_file("reserved_222.dat", 222));
        CHECK(!active_record_stale_file("ticket", 222));
        CHECK(active_record_stale_file("intent11_111.temp", 222));
        CHECK(!active_record_stale_file("ack", 222)); // legacy marker
        CHECK(!active_record_stale_file("reserved_111.dat", 0)); // unknown active
        CHECK(!active_record_stale_file("random_111", 222));
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("all trade tests passed\n");
    return 0;
}
