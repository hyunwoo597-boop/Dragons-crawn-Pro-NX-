#ifndef DCP_TROPHY_RUNTIME_H
#define DCP_TROPHY_RUNTIME_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

unsigned trophy_runtime_primary_unlocked(void);
int trophy_runtime_take_notice(int* id);
unsigned trophy_runtime_board_ids(uint8_t ids[128]);
int trophy_runtime_board_icon(int id, char* path, unsigned capacity);
/* Name from the local trophy pack, grade: 1=P, 2=G, 3=S, 4=B. */
int trophy_runtime_board_metadata(int id, char* name, unsigned capacity, int* grade);
unsigned trophy_runtime_board_total(void);
void trophy_runtime_configure(const char *app0, const char *user_dir);

int32_t trophy_runtime_create_context(int32_t *context, int32_t user, uint32_t label, uint64_t options);
int32_t trophy_runtime_create_handle(int32_t *handle);
int32_t trophy_runtime_register_context(int32_t context, int32_t handle, uint64_t options);
int32_t trophy_runtime_destroy_handle(int32_t handle);
int32_t trophy_runtime_destroy_context(int32_t context);
int32_t trophy_runtime_unlock(int32_t context, int32_t handle, int32_t trophy_id, int32_t *platinum_id);
int32_t trophy_runtime_game_info(int32_t context, int32_t handle, void *details, void *data);
int32_t trophy_runtime_trophy_info(int32_t context, int32_t handle, int32_t trophy_id, void *details, void *data);
int32_t trophy_runtime_unlock_state(int32_t context, int32_t handle, uint32_t *flags, uint32_t *count);

#ifdef __cplusplus
}
#endif

#endif
