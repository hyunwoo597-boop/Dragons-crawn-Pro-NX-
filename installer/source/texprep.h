#pragma once
#include "prompts.h"
#ifdef __cplusplus
extern "C" {
#endif
int px_texprep_game(px_game *g, px_prompt_patch *prompts, px_prompt_patch *manual,
                    void (*progress)(void *,int,uint64_t,uint64_t), void *user,
                    volatile int *cancel, int *count, char *err, size_t errsz);
int px_texprep_game_at(px_game *g, px_prompt_patch *prompts, px_prompt_patch *manual, const char *folder,
                    void (*progress)(void *,int,uint64_t,uint64_t), void *user,
                    volatile int *cancel, int *count, char *err, size_t errsz);
int px_texprep_mark(const char *title, int count, char *err, size_t errsz);
#ifdef __cplusplus
}
#endif
