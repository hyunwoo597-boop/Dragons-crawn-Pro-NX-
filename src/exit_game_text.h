/* Exit Game title text. The title menu adds the PlayStation Store record (388) as its last item and shows the help record
 * 394 for it; the loaded sheet is rewritten in memory before the game builds its string table, so the active language
 * picks the text as for every other row. The sheet keeps its size: the bytes the new strings free are given to the
 * neighbouring records (387, 395) as trailing spaces, so no record moves. The Inn's Boss Battle row takes the Tutorial
 * row the Inn never adds (922) and its help (956); the records after them move, which the string table, filled by walking
 * the sheet after this rewrite, follows, and the freed bytes join the zero padding after the last record. */
#ifndef DCP_EXIT_GAME_TEXT_H
#define DCP_EXIT_GAME_TEXT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EXIT_GAME_SYSTEM_MSG_COUNT 1611
#define EXIT_GAME_INSTALL_RECORD 387
#define EXIT_GAME_ROW_RECORD 388
#define EXIT_GAME_HELP_RECORD 394
#define EXIT_GAME_STORE_HELP_RECORD 395
#define BOSS_BATTLE_INN_ROW_RECORD 922  /* the Inn menu's unused Tutorial row */
#define BOSS_BATTLE_INN_HELP_RECORD 956 /* its unused help line */

typedef struct {
    const char *key; /* the launcher's TextLanguage key */
    const char *language;
    const char *install_original, *help_original; /* records 387 and 394 of this language's SystemMsg */
    const char *row, *help;                        /* the new records 388 and 394 */
    const char *install_unaccented;                /* record 387 where the font could not show its letters */
    int kana_cyrillic;                             /* also matched as the USA font's kana (cyrillic_kana_encode) */
    const char *inn_row, *inn_help;                /* the new records 922 and 956 */
} ExitGameLanguage;

#define EXIT_GAME_LANGUAGE_COUNT 10
extern const ExitGameLanguage exit_game_languages[EXIT_GAME_LANGUAGE_COUNT];

typedef enum {
    EXIT_GAME_TEXT_PATCHED,
    EXIT_GAME_TEXT_ALREADY,
    EXIT_GAME_TEXT_NOT_SYSTEM_MSG, /* another sheet: left alone */
    EXIT_GAME_TEXT_UNKNOWN,        /* a SystemMsg of a language not in the table: left alone */
    EXIT_GAME_TEXT_NO_ROOM
} ExitGameTextStatus;

/* Rewrites the rows of a loaded UTF-8 SystemMsg sheet (FMSB, `size` bytes) whose strings are a language's originals. */
ExitGameTextStatus exit_game_text_patch(uint8_t *sheet, size_t size, const ExitGameLanguage **language);

/* PS4NX: the System Options "Narrator" values of a loaded SystemMsg: the default voice, then one per class, in the order of
 * the narrators' own numbers (snd/narration_gm<number>.awb, 20000 to 80000). */
#define NARRATOR_COUNT 7
#define NARRATOR_FIRST_NUMBER 20000
#define NARRATOR_NUMBER_STEP 10000
extern const int narrator_records[NARRATOR_COUNT];

/* Puts `text` in record `index` of a loaded UTF-8 sheet. The records after it move, into the zeros the sheet keeps after its
 * last one when the text is longer. 0 when the sheet is not one or has no room; the sheet is then untouched. */
int exit_game_text_set_record(uint8_t *sheet, size_t size, uint32_t index, const char *text);

/* Names the narrators a mod has given another voice: `voices` has one entry per narrator, 0 untouched, 1 another voice,
 * 2 a Korean one. Returns how many values were renamed. */
int exit_game_text_name_narrators(uint8_t *sheet, size_t size, const unsigned char voices[NARRATOR_COUNT]);

const char *exit_game_text_status_text(ExitGameTextStatus status);

#ifdef __cplusplus
}
#endif

#endif
