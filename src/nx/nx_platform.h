#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void nx_platform_init(void);
/* Immutable after startup. The cheaper draw path (nx.ini DRAW_FAST=0 turns it off): repeated and merged draws. */
extern int nx_odin_fast;
/* The next frame is built while the GPU thread still works on this one (gnmdriver.cpp; FRAME_AHEAD=0). */
extern int nx_odin_overlap;
void nx_platform_exit(void);
/* PS4NX: writable root (sdmc:/switch/ps4nx/<TITLE> for an installed NSP), game folder (romfs:/game). */
const char *nx_platform_root(void);
const char *nx_platform_game_dir(void);
int nx_platform_game_in_romfs(void);
int nx_platform_shared_font_ko(const void **data, size_t *size);
/* Whether controller `index` (SDL's: 0 = player 1, handheld included; 1-7 = players 2-8) is attached now. The Switch
 * SDL reports all of them connected all the time. */
int nx_npad_present(int index);
int nx_platform_shared_font_ja(const void **data, size_t *size);
int nx_platform_keyboard(const char *initial, const char *header, int max_len, char *out, size_t out_size);
/* PS4NX: the number pad keyboard, up to max_len digits (1 accepted, 2 cancelled, 0 none). */
int nx_platform_keyboard_digits(const char *initial, const char *header, int max_len, char *out, size_t out_size);
void nx_platform_translate_path(const char *ps4_path, char *out, size_t out_size);
int nx_platform_is_applet_mode(void);
uint64_t nx_platform_total_ram_bytes(void);
void nx_platform_heap_info(uint64_t *heap_total, uint64_t *heap_free);
/* The calling (helper) thread on this core, after the game's main thread; _first: before all of the game's threads. */
void nx_platform_use_core(int core);
void nx_platform_use_core_first(int core);
void nx_large_arena_init(void);
uint64_t nx_large_arena_free_bytes(void);
void nx_large_arena_stats(uint64_t *used_bytes, uint64_t *free_bytes, uint64_t *largest_free, int *nalloc, int *nfree);
int nx_platform_has_nxlink(void);
/* Active logging mode, fixed until the next game launch. */
int nx_platform_logging_enabled(void);

/* nx.ini: DCP_* environment variables for a build that has no shell (see HANDOFF_NX.md).
   Safe mode disables the port's guest-hook features and is the default on Switch. */
int nx_platform_safe_mode(void);
int nx_platform_handheld(void);
/* Applies boosted (1) or stock (0) CPU/GPU/EMC clocks immediately via clkrst and updates DCP_NX_BOOST. */
void nx_platform_set_boost(int boost);
/* Updates or appends KEY=VALUE in sdmc:/switch/dragons_crown_pro/nx.ini (deletes KEY if empty) and applies env. */
int nx_platform_save_ini(const char *key, const char *value);

/* Called on each guest thread (and the main thread) before guest code: applies NX_SCHED and logs
   the thread's core and priority. */
void nx_platform_thread_setup(const char *name, int ps4_prio);

/* Host thread placement from nx.ini NX_<key>=prio[:core] (e.g. NX_GPU_THREAD=44:2); logs the result. */
void nx_platform_host_thread_setup(const char *name, const char *key);
void nx_platform_set_realtime_thread(void);

/* CPU census of the threads set up above: a thread leaves it with nx_platform_thread_exit();
   nx_platform_cpu_report() logs the busiest ones since the previous report. */
void nx_platform_thread_exit(void);
void nx_platform_cpu_report(void);
int nx_platform_cpu_report_str(char *buf, size_t size);

/* Ends the process from any thread (window closed / HOME close): restores stock clocks first. */
void nx_platform_quit(void);
/* A system error dialog (short text, then the details on the full screen view). For a start the game refuses. */
void nx_platform_error_dialog(const char *message, const char *details);
/* For the log's performance lines: the time of day with the seconds since the start, and clocks, temperature, how idle the
 * GPU thread's core was since the last call, dock or handheld, and the threads started since then. GPU thread only. */
const char *nx_platform_clock_text(void);
const char *nx_platform_hardware_text(void);
/* Closes the game and starts it again (installed NSP or NRO). */
void nx_platform_restart(void);

/* Appends one line to sdmc:/switch/dragons_crown_pro/logs/bringup.log and to stdout.
   Works before the runtime log exists, so an early exit still leaves a reason on the SD. */
void nx_platform_trace(const char *format, ...);

#ifdef __cplusplus
}
#endif
