#include "exit_game_text.h"

#include <string.h>

#include "cyrillic_glyphs.h"

#define STORE_ROW "PlayStation$Store"
#define SHEET_TABLE_OFFSET 0x20
#define SHEET_TYPE_UTF8 3
#define KANA_TEXT_BYTES 512
#define NOT_THIS_LANGUAGE (-1)

/* UK shares the US text. Japanese and Korean keep the English row words their title menus already use. */
const ExitGameLanguage exit_game_languages[EXIT_GAME_LANGUAGE_COUNT] = {
    {"english", "English", "Data Install", "Install the game to the ##(HDD) for reduced load times.", "Exit Game", "Exit the game.", NULL, 0,
     "Boss Battle", "Choose a boss and fight it."},
    {"german", "German", "Installation", "Installiere das Spiel auf die ##(HDD), um Ladezeiten zu verkürzen.", "Spiel beenden",
     "Beende das Spiel.", NULL, 0, "Bosskampf", "Wähle einen Boss und kämpfe gegen ihn."},
    {"spanish", "Spanish", "Instalación de datos", "Instala el juego en el ##(HDD) para reducir el tiempo de carga.",
     "Salir del juego", "Sal del juego.", NULL, 0, "Batalla de jefes", "Elige un jefe y lucha contra él."},
    {"french", "French", "Installation des données", "Installez le jeu sur le ##(HDD) pour réduire les temps de chargement.",
     "Quitter le jeu", "Quittez le jeu.", NULL, 0, "Combat de boss", "Choisissez un boss et affrontez-le."},
    {"italian", "Italian", "Installazione dei dati", "Installa il gioco sul ##(HDD) per ridurre i tempi di caricamento.",
     "Esci dal gioco", "Esci dal gioco.", NULL, 0, "Sfida ai boss", "Scegli un boss e affrontalo."},
    {"brazilian_portuguese", "Portuguese (Brazil)", "Instalação de Dados",
     "Instale o jogo no ##(HDD) para diminuir os tempos de carregamento.", "Sair do Jogo", "Saia do jogo.",
     "Instalacao de Dados", 0, "Batalha de Chefes", "Escolha um chefe e enfrente-o."},
    {"russian", "Russian", "Установка данных", "Установите игру на ##(HDD), чтобы уменьшить время загрузки.", "Выйти",
     "Выйти из игры.", NULL, 1, "Битва с боссом", "Выберите босса и сразитесь с ним."},
    {"japanese", "Japanese", "Data Install", "##(HDD)にデータをインストールして読み込みを高速化します", "Exit Game", "ゲームを終了します", NULL, 0, "ボスバトル", "ボスを選んで戦います"},
    {"traditional_chinese", "Traditional Chinese", "安裝遊戲資料", "將遊戲資料安裝至##(HDD)中以加速載入速度。", "結束遊戲", "結束遊戲。", NULL, 0, "首領挑戰", "選擇首領進行戰鬥。"},
    {"korean", "Korean", "Data Install", "##(HDD)에 데이터를 설치하여 로딩 시간을 빠르게 합니다", "Exit Game", "게임을 종료합니다", NULL, 0, "보스 배틀", "보스를 골라 싸운다"},
};

typedef struct {
    uint8_t *install, *row, *help, *store_help;
    uint8_t *inn_row, *inn_help;
    uint8_t *strings_end; /* after the last record's terminator */
} Records;

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int find_records(uint8_t *sheet, size_t size, Records *out) {
    if (size < SHEET_TABLE_OFFSET || memcmp(sheet, "FMSB", 4) || sheet[0x18] != SHEET_TYPE_UTF8 ||
        read_u32(sheet + 0x14) != EXIT_GAME_SYSTEM_MSG_COUNT)
        return 0;
    const size_t end = (size_t)read_u32(sheet + 4) + SHEET_TABLE_OFFSET;
    const size_t first = SHEET_TABLE_OFFSET + (size_t)EXIT_GAME_SYSTEM_MSG_COUNT * 8;
    if (end > size - 4 || end <= first || memcmp(sheet + end, "FEOC", 4)) return 0;
    uint8_t *p = sheet + first;
    for (int index = 0; index < EXIT_GAME_SYSTEM_MSG_COUNT; ++index) {
        if (index == EXIT_GAME_INSTALL_RECORD) out->install = p;
        else if (index == EXIT_GAME_ROW_RECORD) out->row = p;
        else if (index == EXIT_GAME_HELP_RECORD) out->help = p;
        else if (index == EXIT_GAME_STORE_HELP_RECORD) out->store_help = p;
        else if (index == BOSS_BATTLE_INN_ROW_RECORD) out->inn_row = p;
        else if (index == BOSS_BATTLE_INN_HELP_RECORD) out->inn_help = p;
        while (p < sheet + end && *p) ++p;
        if (p >= sheet + end) return 0;
        ++p;
    }
    out->strings_end = p;
    return 1;
}

static int is_record(const uint8_t *record, const char *text) {
    return !strcmp((const char *)record, text);
}

/* The row and the help take the place of the Tutorial row and its help, and the records after them move up; the bytes
 * this frees become zeros after the last record, where the sheet's padding already is. */
static int rewrite_inn(Records *records, const char *row, const char *help) {
    const size_t old_row = strlen((const char *)records->inn_row), old_help = strlen((const char *)records->inn_help);
    const size_t row_length = strlen(row), help_length = strlen(help);
    if (row_length + help_length > old_row + old_help) return 0;
    const size_t freed = old_row + old_help - row_length - help_length;
    uint8_t *between = records->inn_row + old_row + 1, *after = records->inn_help + old_help + 1;
    const size_t between_length = (size_t)(records->inn_help - between), after_length = (size_t)(records->strings_end - after);
    memmove(records->inn_row + row_length + 1, between, between_length);
    memcpy(records->inn_row, row, row_length + 1);
    uint8_t *help_at = records->inn_row + row_length + 1 + between_length;
    memcpy(help_at, help, help_length + 1);
    memmove(help_at + help_length + 1, after, after_length);
    records->strings_end -= freed;
    memset(records->strings_end, 0, freed);
    records->inn_help = help_at;
    return 1;
}

/* Where the language's words do not fit, the row still names Boss Battle, in English. */
static void patch_inn(Records *records, const ExitGameLanguage *candidate) {
    const ExitGameLanguage *english = &exit_game_languages[0];
    if (is_record(records->inn_row, candidate->inn_row) || is_record(records->inn_row, english->inn_row)) return;
    if (!rewrite_inn(records, candidate->inn_row, candidate->inn_help) && !rewrite_inn(records, candidate->inn_row, ""))
        rewrite_inn(records, english->inn_row, "");
}

static int patch_as(Records *records, const ExitGameLanguage *candidate) {
    const int done = is_record(records->row, candidate->row) && is_record(records->help, candidate->help);
    const int install = is_record(records->install, candidate->install_original) ||
                        (candidate->install_unaccented && is_record(records->install, candidate->install_unaccented));
    const int original = install && is_record(records->row, STORE_ROW) && is_record(records->help, candidate->help_original);
    if (!original && !done) return NOT_THIS_LANGUAGE;
    if (done) {
        patch_inn(records, candidate);
        return EXIT_GAME_TEXT_ALREADY;
    }
    const size_t install_length = strlen((const char *)records->install), store_length = strlen(STORE_ROW);
    const size_t help_length = strlen(candidate->help_original), store_help_length = strlen((const char *)records->store_help);
    const size_t row_length = strlen(candidate->row), new_help_length = strlen(candidate->help);
    if (row_length > store_length || new_help_length > help_length) return EXIT_GAME_TEXT_NO_ROOM;
    const size_t spare = store_length - row_length;
    memset(records->install + install_length, ' ', spare);
    records->install[install_length + spare] = 0;
    memcpy(records->install + install_length + spare + 1, candidate->row, row_length + 1);
    memcpy(records->help, candidate->help, new_help_length + 1);
    memmove(records->help + new_help_length + 1, records->store_help, store_help_length);
    memset(records->help + new_help_length + 1 + store_help_length, ' ', help_length - new_help_length);
    records->help[help_length + 1 + store_help_length] = 0;
    patch_inn(records, candidate);
    return EXIT_GAME_TEXT_PATCHED;
}

static int patch_as_kana(Records *records, const ExitGameLanguage *candidate) {
    static char text[6][KANA_TEXT_BYTES];
    const char *const plain[6] = {candidate->install_original, candidate->help_original, candidate->row, candidate->help,
                                  candidate->inn_row, candidate->inn_help};
    for (int i = 0; i < 6; ++i) {
        if (!cyrillic_kana_encode(plain[i], text[i], sizeof(text[i]))) return NOT_THIS_LANGUAGE;
    }
    const ExitGameLanguage kana = {candidate->key, candidate->language, text[0], text[1], text[2], text[3], NULL, 0,
                                   text[4], text[5]};
    return patch_as(records, &kana);
}

ExitGameTextStatus exit_game_text_patch(uint8_t *sheet, size_t size, const ExitGameLanguage **language) {
    Records records;
    if (!find_records(sheet, size, &records)) return EXIT_GAME_TEXT_NOT_SYSTEM_MSG;
    for (size_t i = 0; i < EXIT_GAME_LANGUAGE_COUNT; ++i) {
        const ExitGameLanguage *candidate = &exit_game_languages[i];
        int status = patch_as(&records, candidate);
        if (status == NOT_THIS_LANGUAGE && candidate->kana_cyrillic) status = patch_as_kana(&records, candidate);
        if (status == NOT_THIS_LANGUAGE) continue;
        if (language) *language = candidate;
        return (ExitGameTextStatus)status;
    }
    return EXIT_GAME_TEXT_UNKNOWN;
}

const int narrator_records[NARRATOR_COUNT] = {405, 407, 408, 409, 410, 411, 412};

/* The sheet's records: the one at `index`, and the end of the last. 0 when it is not a whole UTF-8 sheet with that record. */
static int walk_records(uint8_t *sheet, size_t size, uint32_t index, uint8_t **record, uint8_t **strings_end, uint8_t **sheet_end) {
    if (size < SHEET_TABLE_OFFSET + 4 || memcmp(sheet, "FMSB", 4) || sheet[0x18] != SHEET_TYPE_UTF8) return 0;
    const uint32_t count = read_u32(sheet + 0x14);
    const size_t end = (size_t)read_u32(sheet + 4) + SHEET_TABLE_OFFSET;
    const size_t first = SHEET_TABLE_OFFSET + (size_t)count * 8;
    if (index >= count || count > 100000 || end > size - 4 || end <= first || memcmp(sheet + end, "FEOC", 4)) return 0;
    uint8_t *p = sheet + first;
    for (uint32_t i = 0; i < count; ++i) {
        if (i == index) *record = p;
        while (p < sheet + end && *p) ++p;
        if (p >= sheet + end) return 0;
        ++p;
    }
    *strings_end = p;
    *sheet_end = sheet + end;
    return 1;
}

int exit_game_text_set_record(uint8_t *sheet, size_t size, uint32_t index, const char *text) {
    uint8_t *record, *strings_end, *end;
    if (!walk_records(sheet, size, index, &record, &strings_end, &end)) return 0;
    const size_t old_length = strlen((const char *)record), length = strlen(text);
    if (length > old_length) {
        size_t zeros = 0;
        while (strings_end + zeros < end && !strings_end[zeros]) ++zeros;
        if (zeros < length - old_length) return 0;
    }
    uint8_t *after = record + old_length + 1;
    memmove(record + length + 1, after, (size_t)(strings_end - after));
    memcpy(record, text, length + 1);
    if (length < old_length) memset(strings_end - (old_length - length), 0, old_length - length);
    return 1;
}

/* A Hangul syllable, U+AC00 to U+D7A3, anywhere in the text. */
static int has_hangul(const char *text) {
    for (const uint8_t *p = (const uint8_t *)text; *p; ++p)
        if ((*p == 0xea && p[1] >= 0xb0) || *p == 0xeb || *p == 0xec || (*p == 0xed && p[1] && p[1] <= 0x9e)) return 1;
    return 0;
}

int exit_game_text_name_narrators(uint8_t *sheet, size_t size, const unsigned char voices[NARRATOR_COUNT]) {
    if (size < SHEET_TABLE_OFFSET || read_u32(sheet + 0x14) != EXIT_GAME_SYSTEM_MSG_COUNT) return 0;
    int several = 0, named = 0;
    for (int i = 0; i < NARRATOR_COUNT; ++i) several += voices[i] != 0;
    for (int i = 0; i < NARRATOR_COUNT; ++i) {
        uint8_t *record, *strings_end, *end;
        if (!voices[i] || !walk_records(sheet, size, (uint32_t)narrator_records[i], &record, &strings_end, &end)) continue;
        const char *old = (const char *)record;
        /* The font of another language has no Hangul. */
        const char *voice = has_hangul(old) ? (voices[i] == 2 ? "한국어 음성" : "모드 음성") : voices[i] == 2 ? "Korean Voice" : "Mod Voice";
        if (!strncmp(old, voice, strlen(voice))) continue; /* a sheet already gone through */
        char text[96];
        size_t used = strlen(voice);
        memcpy(text, voice, used + 1);
        /* Two or more: whose place each has, as the game names it: "아마존 (일본어)" gives "한국어 음성 (아마존)". */
        if (several > 1) {
            size_t who = strcspn(old, "(");
            for (const char *wide = strstr(old, "\xef\xbc\x88"); wide && (size_t)(wide - old) < who;) who = (size_t)(wide - old);
            while (who && old[who - 1] == ' ') --who;
            if (who && used + who + 4 <= sizeof(text)) {
                memcpy(text + used, " (", 2);
                memcpy(text + used + 2, old, who);
                memcpy(text + used + 2 + who, ")", 2);
            }
        }
        if (exit_game_text_set_record(sheet, size, (uint32_t)narrator_records[i], text) ||
            exit_game_text_set_record(sheet, size, (uint32_t)narrator_records[i], voice))
            ++named;
    }
    return named;
}

const char *exit_game_text_status_text(ExitGameTextStatus status) {
    switch (status) {
    case EXIT_GAME_TEXT_PATCHED: return "patched";
    case EXIT_GAME_TEXT_ALREADY: return "already patched";
    case EXIT_GAME_TEXT_NOT_SYSTEM_MSG: return "not the SystemMsg sheet";
    case EXIT_GAME_TEXT_UNKNOWN: return "language not recognised";
    case EXIT_GAME_TEXT_NO_ROOM: return "text does not fit";
    }
    return "unknown";
}
