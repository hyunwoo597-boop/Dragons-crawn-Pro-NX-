// PS4NX voice chat (see voice_chat.h).
#include "voice_chat.h"
#include "dcp_party.h"
#include "comms_bridge.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "net/background.h"
#include "net/peer_socket.h"
#include "runtime_online.h"

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace {

constexpr int kRate = 16000;
constexpr int kFrame = 320;                  // 20 ms
constexpr size_t kBody = 8 + kFrame / 2;     // header + 4-bit samples
constexpr int kPrebuffer = kRate * 60 / 1000;
constexpr int kMaxBuffered = kRate / 2;      // past half a second, the oldest audio is dropped
constexpr int kTrimTo = kRate / 10;

std::atomic<int> enabled{0};
std::atomic<int> ptt_button{-1};
std::atomic<int> ptt_held{0};
std::atomic<int> status{0};
std::atomic<uint64_t> heard_until_ms{0};
std::atomic<int> mic_started{0};

// The audio thread publishes accounts whose decoded samples reached the mixer.
// Resolve accounts against the current room when drawing, since party slots can change.
constexpr size_t kRemoteSpeakers = 3;
std::atomic<uint64_t> playing_accounts[kRemoteSpeakers]{};


uint64_t NowMs() {
#ifdef __SWITCH__
    return armTicksToNs(armGetSystemTick()) / 1000000ull;
#else
    return 0;
#endif
}

// ---- IMA ADPCM ----
const int kSteps[89] = {7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
                        25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
                        88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
                        307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
                        1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
                        3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
                        12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
const int kIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

struct Adpcm {
    int predictor = 0;
    int index = 0;
};

int DecodeNibble(Adpcm& s, int nibble) {
    const int step = kSteps[s.index];
    int diff = step >> 3;
    if (nibble & 1) diff += step >> 2;
    if (nibble & 2) diff += step >> 1;
    if (nibble & 4) diff += step;
    s.predictor += (nibble & 8) ? -diff : diff;
    s.predictor = std::clamp(s.predictor, -32768, 32767);
    s.index = std::clamp(s.index + kIndex[nibble], 0, 88);
    return s.predictor;
}

int EncodeSample(Adpcm& s, int sample) {
    const int step = kSteps[s.index];
    int diff = sample - s.predictor;
    int nibble = 0;
    if (diff < 0) {
        nibble = 8;
        diff = -diff;
    }
    if (diff >= step) { nibble |= 4; diff -= step; }
    if (diff >= step >> 1) { nibble |= 2; diff -= step >> 1; }
    if (diff >= step >> 2) nibble |= 1;
    DecodeNibble(s, nibble); // the encoder follows the decoder exactly
    return nibble;
}

// ---- receiving and mixing (audio thread) ----
struct Stream {
    std::vector<int16_t> ring = std::vector<int16_t>(kRate);
    size_t head = 0, count = 0; // read position, samples buffered
    double frac = 0;
    bool playing = false;
    bool have_seq = false;
    uint16_t last_seq = 0;
    uint64_t last_ms = 0;

    void Push(int16_t v) {
        if (count == ring.size()) {
            head = (head + 1) % ring.size();
            --count;
        }
        ring[(head + count) % ring.size()] = v;
        ++count;
    }
    int16_t At(size_t i) const { return ring[(head + i) % ring.size()]; }
};

std::map<uint64_t, Stream> streams;

void Decode(Stream& stream, const uint8_t* body, size_t size) {
    if (size != kBody || body[0] != 'V' || body[1] != 1) return;
    const uint16_t seq = uint16_t(body[2] | body[3] << 8);
    if (stream.have_seq && int16_t(seq - stream.last_seq) <= 0) return; // late or repeated
    stream.have_seq = true;
    stream.last_seq = seq;
    Adpcm s;
    s.predictor = int16_t(body[4] | body[5] << 8);
    s.index = std::min<int>(body[6], 88);
    for (int i = 0; i < kFrame / 2; ++i) {
        const uint8_t b = body[8 + i];
        stream.Push(int16_t(DecodeNibble(s, b & 15)));
        stream.Push(int16_t(DecodeNibble(s, b >> 4)));
    }
    if (stream.count > size_t(kMaxBuffered)) {
        const size_t drop = stream.count - kTrimTo;
        stream.head = (stream.head + drop) % stream.ring.size();
        stream.count -= drop;
    }
}

// ---- microphone (its own thread) ----
#ifdef __SWITCH__
constexpr size_t kInBytes = 0x1000;
constexpr int kInBuffers = 4;

void SendFrame(const int16_t* pcm, uint16_t seq, Adpcm& state) {
    uint8_t body[kBody];
    body[0] = 'V';
    body[1] = 1;
    body[2] = uint8_t(seq);
    body[3] = uint8_t(seq >> 8);
    body[4] = uint8_t(state.predictor);
    body[5] = uint8_t(state.predictor >> 8);
    body[6] = uint8_t(state.index);
    body[7] = 0;
    for (int i = 0; i < kFrame / 2; ++i) {
        const int lo = EncodeSample(state, pcm[2 * i]);
        const int hi = EncodeSample(state, pcm[2 * i + 1]);
        body[8 + i] = uint8_t(lo | hi << 4);
    }
    const std::shared_ptr<dcp::net::PeerSocket> socket = dcp::online::peer_socket();
    if (socket) socket->send_voice(body, sizeof(body));
}

bool OpenMicrophone(u32* rate, u32* channels) {
    Result rc = audinInitialize();
    if (R_FAILED(rc)) {
        std::printf("Voice: microphone service unavailable (0x%x)\n", rc);
        return false;
    }
    // A USB headset shows as its own device; the default is the headset jack.
    char names[8][0x100] = {};
    u32 count = 0;
    std::string chosen = "default";
    if (R_SUCCEEDED(audinListAudioIns(&names[0][0], 8, &count))) {
        for (u32 i = 0; i < count && i < 8; ++i) {
            std::printf("Voice: input device %u: %s\n", i, names[i]);
            if (std::strcmp(names[i], "BuiltInHeadset") != 0 && names[i][0]) {
                char out[0x100] = {};
                PcmFormat format;
                AudioInState state;
                serviceClose(audinGetServiceSession_AudioIn());
                u32 r = 0, c = 0;
                if (R_SUCCEEDED(audinOpenAudioIn(names[i], out, 48000, 2 << 16, &r, &c, &format, &state))) {
                    chosen = names[i];
                    *rate = r;
                    *channels = c;
                    std::printf("Voice: using %s (%u Hz, %u channels)\n", names[i], r, c);
                    return true;
                }
                std::printf("Voice: %s did not open; back to the headset jack\n", names[i]);
                audinExit();
                if (R_FAILED(audinInitialize())) return false;
                break;
            }
        }
    }
    *rate = audinGetSampleRate();
    *channels = audinGetChannelCount();
    std::printf("Voice: using the headset jack (%u Hz, %u channels)\n", *rate, *channels);
    return true;
}

void MicrophoneThread() {
    u32 rate = 48000, channels = 2;
    if (!OpenMicrophone(&rate, &channels) || !rate || !channels) {
        status.fetch_or(VOICE_STATUS_NO_MIC);
        mic_started.store(0);
        return;
    }
    if (channels > 8) channels >>= 16; // some firmwares report the count in the upper half
    if (!channels) channels = 2;
    std::vector<uint8_t*> memory;
    AudioInBuffer buffers[kInBuffers] = {};
    for (int i = 0; i < kInBuffers; ++i) {
        uint8_t* data = static_cast<uint8_t*>(aligned_alloc(0x1000, kInBytes));
        memory.push_back(data);
        std::memset(data, 0, kInBytes);
        buffers[i].buffer = data;
        buffers[i].buffer_size = kInBytes;
        buffers[i].data_size = kInBytes;
        audinAppendAudioInBuffer(&buffers[i]);
    }
    if (R_FAILED(audinStartAudioIn())) {
        std::printf("Voice: the microphone did not start\n");
        status.fetch_or(VOICE_STATUS_NO_MIC);
        audinExit();
        mic_started.store(0);
        return;
    }
    std::printf("Voice: microphone ready\n");
    int16_t frame[kFrame];
    int filled = 0;
    double phase = 0, sum = 0;
    int summed = 0;
    const double step = double(rate) / kRate;
    uint16_t seq = 0;
    Adpcm state;
    bool was_talking = false;
    while (enabled.load()) {
        AudioInBuffer* released = nullptr;
        u32 n = 0;
        if (R_FAILED(audinGetReleasedAudioInBuffer(&released, &n)) || !n || !released) {
            svcSleepThread(5000000);
            continue;
        }
        const bool talking = ptt_held.load() != 0;
        if (talking && !was_talking) state = Adpcm{};
        was_talking = talking;
        status.store((status.load() & ~VOICE_STATUS_TALKING) | (talking ? VOICE_STATUS_TALKING : 0));
        const int16_t* pcm = static_cast<const int16_t*>(released->buffer);
        const size_t samples = released->data_size / sizeof(int16_t) / channels;
        for (size_t i = 0; i < samples; ++i) {
            int mono = 0;
            for (u32 c = 0; c < channels; ++c) mono += pcm[i * channels + c];
            sum += double(mono) / channels;
            ++summed;
            phase += 1.0;
            if (phase < step) continue;
            phase -= step;
            frame[filled++] = int16_t(std::clamp(sum / summed * 1.5, -32768.0, 32767.0)); // a little gain for headset mics
            sum = 0;
            summed = 0;
            if (filled == kFrame) {
                filled = 0;
                if (talking) SendFrame(frame, seq++, state);
            }
        }
        released->data_size = kInBytes;
        audinAppendAudioInBuffer(released);
    }
    audinStopAudioIn();
    audinExit();
    for (uint8_t* data : memory) std::free(data);
    status.fetch_and(~VOICE_STATUS_TALKING);
    mic_started.store(0);
    std::printf("Voice: microphone closed\n");
}
#endif

} // namespace

extern "C" void voice_chat_configure(int on, int button) {
    enabled.store(on ? 1 : 0);
    ptt_button.store(button);
    if (!on) {
        ptt_held.store(0);
        return;
    }
#ifdef __SWITCH__
    int expected = 0;
    if (mic_started.compare_exchange_strong(expected, 1)) {
        status.fetch_and(~VOICE_STATUS_NO_MIC);
        dcp::net::run_detached([] { MicrophoneThread(); });
    }
#endif
}

extern "C" void voice_chat_load_settings(void) {
    const char* on = std::getenv("DCP_VOICE");
    const char* button = std::getenv("DCP_VOICE_PTT");
    const int binding = (!button || !*button || std::strcmp(button, "ZL") == 0)
                            ? VOICE_PTT_ZL : std::atoi(button);
    voice_chat_configure(on && on[0] == '1', binding);
}

extern "C" int voice_chat_enabled(void) { return enabled.load(); }
extern "C" int voice_chat_ptt_button(void) { return enabled.load() ? ptt_button.load() : -1; }
extern "C" void voice_chat_set_ptt(int held) { ptt_held.store(enabled.load() && held ? 1 : 0); }

extern "C" int voice_chat_status(void) {
    int s = status.load();
    if (!enabled.load()) return 0;
    if (NowMs() < heard_until_ms.load()) s |= VOICE_STATUS_HEARING;
    return s;
}

extern "C" unsigned voice_chat_speaking_slots(void) {
    if (!enabled.load()) return 0;
    const auto room = dcp::online::comms_room();
    if (room.members < 2 || room.slot < 0 || room.slot >= 4) return 0;
    // Bits by party slot: online, the game's units take the room member slot (dcp::party::MemberSlot) on every machine.
    unsigned mask = (ptt_held.load() && (status.load() & VOICE_STATUS_TALKING)) ? 1u << comms_bridge_unit_slot_of(room.slot) : 0;
    for (const auto& peer : room.peers) {
        if (!peer.account || peer.slot < 0 || peer.slot >= 4 || peer.slot == room.slot) continue;
        for (const auto& account : playing_accounts) {
            if (account.load() == peer.account) mask |= 1u << comms_bridge_unit_slot_of(peer.slot);
        }
    }
    return mask;
}

extern "C" void voice_chat_mix(int16_t* stereo, size_t frames) {
    if (!enabled.load()) {
        if (!streams.empty()) streams.clear();
        for (auto& account : playing_accounts) account.store(0);
        return;
    }
    const std::shared_ptr<dcp::net::PeerSocket> socket = dcp::online::peer_socket();
    if (!socket) {
        for (auto& account : playing_accounts) account.store(0);
        streams.clear();
        return;
    }
    const uint64_t now = NowMs();
    for (const dcp::net::PeerSocket::VoicePacket& packet : socket->take_voice()) {
        Stream& stream = streams[packet.account];
        stream.last_ms = now;
        Decode(stream, packet.body.data(), packet.body.size());
    }
    const double step = double(kRate) / 48000.0;
    bool heard = false;
    uint64_t playing[kRemoteSpeakers]{};
    size_t count = 0;
    for (auto it = streams.begin(); it != streams.end();) {
        Stream& s = it->second;
        if (now - s.last_ms > 5000 && !s.count) {
            it = streams.erase(it);
            continue;
        }
        if (!s.playing && s.count >= size_t(kPrebuffer)) s.playing = true;
        if (s.playing) {
            heard = true;
            if (frames && s.count >= 2 && count < kRemoteSpeakers) playing[count++] = it->first;
            for (size_t f = 0; f < frames; ++f) {
                if (s.count < 2) {
                    s.playing = false;
                    break;
                }
                const double a = s.At(0), b = s.At(1);
                const int v = int(a + (b - a) * s.frac);
                for (int c = 0; c < 2; ++c) {
                    const int mixed = stereo[2 * f + c] + v;
                    stereo[2 * f + c] = int16_t(std::clamp(mixed, -32768, 32767));
                }
                s.frac += step;
                while (s.frac >= 1.0 && s.count >= 2) {
                    s.frac -= 1.0;
                    s.head = (s.head + 1) % s.ring.size();
                    --s.count;
                }
            }
        }
        ++it;
    }
    for (size_t i = 0; i < kRemoteSpeakers; ++i) playing_accounts[i].store(playing[i]);
    if (heard) heard_until_ms.store(now + 300);
}
