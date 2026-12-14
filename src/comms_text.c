#include "comms_text.h"

#include <stdatomic.h>
#include <string.h>

#include "cyrillic_glyphs.h"

typedef struct {
    const char *key;
    const char *text[COMMS_TEXT_MESSAGES];
} Language;

/* Page 1 is the original eight ids. Page 2 is the eight additional phrases in the requested order. */
static const Language kLanguages[COMMS_TEXT_LANGUAGES] = {
    {"english", {"Hello", "Thanks", "Good job", "Follow me", "Group up", "Need help", "Ready", "Let's go",
                 "You saw my chest?", "Cow or person?", "Damn... enough...", "Just... go away...", "Wait a moment...",
                 "Attack", "I'm stopping here...", "Save me."}},
    {"french", {"Salut", "Merci", "Bien joué", "Suivez-moi", "Regroupez-vous", "Besoin d'aide", "Prêt", "On y va",
                "Vous avez regardé ?", "Vache ou personne ?", "Merde... ça suffit...", "Va-t'en...", "Un instant...",
                "Attaquez", "Je m'arrête ici...", "Sauvez-moi."}},
    {"german", {"Hallo", "Danke", "Gut gemacht", "Folgt mir", "Sammeln", "Brauche Hilfe", "Bereit", "Los geht's",
                "Hast du geschaut?", "Kuh oder Mensch?", "Verdammt... genug...", "Geh weg...", "Warte kurz...",
                "Angreifen", "Für mich war's das...", "Rette mich."}},
    {"italian", {"Ciao", "Grazie", "Ben fatto", "Seguitemi", "Riuniamoci", "Serve aiuto", "Pronto", "Andiamo",
                 "Hai guardato?", "Mucca o persona?", "Cazzo... basta...", "Vattene...", "Un momento...", "Attacca",
                 "Io mi fermo qui...", "Salvami."}},
    {"spanish", {"Hola", "Gracias", "Buen trabajo", "Seguidme", "Agrupaos", "Necesito ayuda", "Listo", "Vamos",
                 "¿Estabas mirando?", "¿Vaca o persona?", "Joder... basta...", "Vete...", "Un momento...", "Ataca",
                 "Yo lo dejo aquí...", "Sálvame."}},
    {"brazilian_portuguese",
        {"Olá", "Valeu", "Bom trabalho", "Me sigam", "Juntem-se", "Preciso de ajuda", "Pronto", "Vamos lá",
         "Você estava olhando?", "Vaca ou pessoa?", "Droga... chega...", "Vai embora...", "Um momento...", "Ataque",
         "Eu paro por aqui...", "Me salva."}},
    {"russian", {"Привет", "Спасибо", "Отлично", "За мной", "Держимся вместе", "Нужна помощь", "Готов", "Вперед",
                 "Ты смотрел?", "Корова или человек?", "Чёрт... хватит...", "Уйди...", "Подожди...", "Атакуй",
                 "Я дальше не пойду...", "Спаси меня."}},
    {"japanese", {"こんにちは", "ありがとう", "ナイス", "ついてきて", "集合", "助けて", "準備OK", "行こう",
                  "今、胸を見たでしょ？", "牛なの？人なの？", "くそっ...もう...", "ちょっと...消えて...", "ちょっと待って...",
                  "攻撃して", "私はここまで...", "助けて。"}},
    {"traditional_chinese", {"你好", "謝謝", "幹得好", "跟我來", "集合", "需要幫助", "準備好了", "出發吧",
                              "你剛才看我胸部了吧？", "是乳牛？還是人？", "可惡...夠了...", "走開...", "等一下...",
                              "攻擊", "我只能到這裡了...", "救救我。"}},
    {"korean", {"안녕", "공격해", "잠깐만", "따라와", "모여", "도와줘", "준비됐어", "OK",
                "마을로 가자", "계속 모험하자", "잡았다.!!", "잘 가 ~", "잠시만..",
                "공격해", "나는 여기까지만..", "수고했어~"}}, /* PS4NX page 1 wording and custom page 2 */
};

enum { TEXT_BYTES = 160 };

static struct {
    char text[COMMS_TEXT_MESSAGES][TEXT_BYTES];
    Language language;
} kana;

static _Atomic(const Language *) active = &kLanguages[0];

static const Language *kana_copy(const Language *source) {
    kana.language = *source;
    for (int i = 0; i < COMMS_TEXT_MESSAGES; ++i) {
        if (!cyrillic_kana_encode(source->text[i], kana.text[i], TEXT_BYTES)) return NULL;
        kana.language.text[i] = kana.text[i];
    }
    return &kana.language;
}

int comms_text_set_language(const char *key, int kana_cyrillic) {
    for (int i = 0; key && i < COMMS_TEXT_LANGUAGES; ++i) {
        if (strcmp(key, kLanguages[i].key)) continue;
        const Language *chosen = kana_cyrillic ? kana_copy(&kLanguages[i]) : &kLanguages[i];
        atomic_store(&active, chosen ? chosen : &kLanguages[0]);
        return chosen != NULL;
    }
    atomic_store(&active, &kLanguages[0]);
    return 0;
}

const char *comms_text_language(void) {
    return atomic_load(&active)->key;
}

const char *comms_text_message(int id) {
    return id >= 0 && id < COMMS_TEXT_MESSAGES ? atomic_load(&active)->text[id] : "";
}

const char *comms_text_lookup(const char *language_key, int id) {
    for (int i = 0; language_key && i < COMMS_TEXT_LANGUAGES; ++i)
        if (!strcmp(language_key, kLanguages[i].key)) return id >= 0 && id < COMMS_TEXT_MESSAGES ? kLanguages[i].text[id] : "";
    return NULL;
}

size_t comms_text_game_utf16(int id, uint16_t *out, size_t capacity) {
    if (id < 0 || id >= COMMS_TEXT_MESSAGES || !out || capacity < 2) return 0;
    const Language *language = atomic_load(&active);
    const unsigned char *p = (const unsigned char *)language->text[id];
    size_t n = 0;
    while (*p && n + 2 < capacity) {
        uint32_t cp = *p++;
        int extra = cp >= 0xf0 ? 3 : cp >= 0xe0 ? 2 : cp >= 0xc0 ? 1 : 0;
        cp = extra == 3 ? cp & 0x07 : extra == 2 ? cp & 0x0f : extra == 1 ? cp & 0x1f : cp;
        while (extra-- > 0 && (*p & 0xc0) == 0x80) cp = (cp << 6) | (*p++ & 0x3f);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out[n++] = (uint16_t)(0xd800 + (cp >> 10));
            out[n++] = (uint16_t)(0xdc00 + (cp & 0x3ff));
        } else {
            out[n++] = (uint16_t)cp;
        }
    }
    out[n] = 0;
    return n;
}

const char *comms_text_language_key(int index) {
    return index >= 0 && index < COMMS_TEXT_LANGUAGES ? kLanguages[index].key : NULL;
}

