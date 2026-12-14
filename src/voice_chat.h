// PS4NX voice chat between Switch players of an online room: push to talk, a USB-C or 3.5 mm headset microphone,
// 16 kHz mono IMA ADPCM in unreliable peer datagrams (PeerSocket::send_voice), mixed into the game's audio output.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    VOICE_STATUS_TALKING = 1,   // the button is held and the microphone is sending
    VOICE_STATUS_HEARING = 2,   // someone's voice is playing
    VOICE_STATUS_NO_MIC = 4,    // the microphone could not be opened
};

enum { VOICE_PTT_ZL = -2 };

// nx.ini VOICE (0/1) and VOICE_PTT (ZL or an SDL button number). Starts the microphone thread when on.
void voice_chat_configure(int enabled, int ptt_button);
void voice_chat_load_settings(void);
int voice_chat_enabled(void);
// The button that is held to talk while voice chat is on, -1 otherwise; the pad code keeps it from the game.
int voice_chat_ptt_button(void);
void voice_chat_set_ptt(int held);
// Adds the voices heard to `frames` frames of 48 kHz stereo 16-bit output (the audio thread).
void voice_chat_mix(int16_t* stereo, size_t frames);
int voice_chat_status(void);
// One bit per speaking party slot (0..3). Query once per rendered frame.
unsigned voice_chat_speaking_slots(void);
void voice_anchor_request(unsigned mask);
int voice_anchor_get(unsigned slot,float* x,float* y);

#ifdef __cplusplus
}
#endif
