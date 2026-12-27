// PS4NX: makes the half-resolution copies of the game's big textures ahead of time (Settings > Graphics).
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

enum TexHalfPrebuildState { TEXHALF_IDLE = 0, TEXHALF_RUNNING, TEXHALF_DONE, TEXHALF_FAILED };

// Starts on its own thread; ignored while one runs.
void texhalf_prebuild_start(void);
// The state, the texture packs gone through and in all, and the big textures ready so far.
int texhalf_prebuild_poll(int* done, int* total, int* found);
// 1 when the last run had nothing to do: every pack was gone through before.
int texhalf_prebuild_nothing_new(void);

#ifdef __cplusplus
}
#endif
