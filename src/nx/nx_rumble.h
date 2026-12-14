#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Sets the rumble of a player's controller (0 = player 1, which also drives the handheld Joy-Con); 0,0 stops it. */
void nx_rumble(int player, unsigned char large, unsigned char small);
#ifdef __cplusplus
}
#endif
