/* What the in-game overlay shows about online play (runtime_online.cpp), without the network headers. */
#ifndef DCP_RUNTIME_ONLINE_OVERLAY_H
#define DCP_RUNTIME_ONLINE_OVERLAY_H

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when Online Play is on (dcp.ini or DCP_ONLINE), even if this build or identity then keeps the game offline. */
int runtime_online_play_enabled(void);
/* The worst P2P round trip in ms among the game's connected peers; -1 when offline or no peer has measured one. */
int runtime_online_peer_ping_ms(void);
/* Copies the next online notice for the player into text (NUL-terminated) and returns 1; 0 when there is none. */
int runtime_online_take_notice(char *text, int size);

#define RUNTIME_ONLINE_MAX_FRIENDS 128
#define RUNTIME_ONLINE_MAX_TEST_LINES 8

enum { RUNTIME_ONLINE_LINK_OFF, RUNTIME_ONLINE_LINK_CONNECTING, RUNTIME_ONLINE_LINK_UP, RUNTIME_ONLINE_LINK_UNREACHABLE };
enum { RUNTIME_ONLINE_TEST_IDLE, RUNTIME_ONLINE_TEST_RUNNING, RUNTIME_ONLINE_TEST_DONE };
enum { RUNTIME_ONLINE_MARK_OK, RUNTIME_ONLINE_MARK_NOTE, RUNTIME_ONLINE_MARK_PROBLEM };

typedef struct {
    char name[24];
    char status[80]; /* "Online, in a room · Windows · v0.8.0", as the launcher words it */
    int online;
    int incompatible;
} RuntimeOnlineFriend;

typedef struct {
    int mark;
    char label[32];
    char text[160];
} RuntimeOnlineTestLine;

/* A copy of what the Online page shows, taken under the runtime's locks; the overlay holds no network state. */
typedef struct {
    int active; /* the game goes online: a supported build, its imports and an identity */
    int link;   /* RUNTIME_ONLINE_LINK_* of the game's lobby connection */
    char name[24];
    char friend_code[16]; /* empty until the lobby has answered */
    int friends_known;    /* the lobby has sent the friend list at least once */
    int friend_total;     /* may exceed RUNTIME_ONLINE_MAX_FRIENDS */
    int friend_count;     /* entries filled in `friends` */
    RuntimeOnlineFriend friends[RUNTIME_ONLINE_MAX_FRIENDS];
    int test;             /* RUNTIME_ONLINE_TEST_* */
    int test_ready;
    char test_verdict[96];
    int test_line_count;
    RuntimeOnlineTestLine test_lines[RUNTIME_ONLINE_MAX_TEST_LINES];
} RuntimeOnlinePage;

/* Copies what the game's own Online runtime already knows into `page`. It only reads: it never connects, retries, sends or
 * refreshes anything, and never waits on the network. */
void runtime_online_page_update(RuntimeOnlinePage *page);
/* Starts the launcher's Connection test on a worker thread; ignored while one runs. */
void runtime_online_page_run_test(void);

/* PS4NX (Switch): the friends the PC launcher manages, in the Options menu. A lobby link of its own runs while the
 * Online page is shown (`shown`); the same identity and dcp.ini as the game. */
#define RUNTIME_ONLINE_SOCIAL_MAX 32
typedef struct {
    char account[24]; /* names the player in requests; never shown */
    char name[24];
    char status[80];
    int online;
    int incompatible;
    int level;           /* PS4NX: the friend's character (0: not said) */
    int character_class; /* 0 Fighter .. 5 Wizard; -1: not said */
} RuntimeOnlinePlayer;
typedef struct {
    char player[64]; /* the listing's handle; never shown */
    char name[24];
    char version[24];
    int relation; /* RUNTIME_ONLINE_LOBBY_* */
} RuntimeOnlineLobbyPlayer;
enum { RUNTIME_ONLINE_LOBBY_NONE, RUNTIME_ONLINE_LOBBY_PENDING, RUNTIME_ONLINE_LOBBY_FRIEND, RUNTIME_ONLINE_LOBBY_INCOMING };
typedef struct {
    int enabled;          /* online_enabled in dcp.ini now (the game itself follows it from the next start) */
    int early_story;      /* early_story_online in dcp.ini now (next start) */
    char name[24];        /* the online name as the lobby gets it */
    int link;             /* RUNTIME_ONLINE_LINK_* of this link */
    char friend_code[16];
    char notice[160];
    int fetched;
    int friend_count, incoming_count, outgoing_count;
    RuntimeOnlinePlayer friends[RUNTIME_ONLINE_SOCIAL_MAX], incoming[RUNTIME_ONLINE_SOCIAL_MAX],
        outgoing[RUNTIME_ONLINE_SOCIAL_MAX];
    /* The public Lobby (show_in_lobby): players listed so others can send them a friend request. */
    int lobby_visible;
    int lobby_fetched, lobby_refreshing;
    int lobby_count, lobby_total;
    char lobby_problem[96];
    RuntimeOnlineLobbyPlayer lobby[RUNTIME_ONLINE_SOCIAL_MAX];
    /* PS4NX: 1 while signed in to our own Switch-only lobby (the game's crossplay option is off), 0 on the official
       one. Friends, the public lobby and rooms are kept per server, so the menu says which one this is. */
    int lobby_ours;
} RuntimeOnlineSocial;
void runtime_online_social_update(RuntimeOnlineSocial *social, int shown);
void runtime_online_social_add(const char *code);
void runtime_online_social_accept(const char *account);
void runtime_online_social_decline(const char *account);
/* PS4NX: removes a friend from the friend list (both sides). */
void runtime_online_social_remove(const char *account);
/* Saves online_enabled / online_name to dcp.ini; 1 when written. The game reads them at start. */
int runtime_online_save_enabled(int on);
int runtime_online_save_name(const char *name);
int runtime_online_save_early_story(int on);
int runtime_online_save_lobby_visible(int on);
void runtime_online_lobby_request(const char *player); /* a friend request, or accepting theirs */
void runtime_online_lobby_decline(const char *player);
void runtime_online_lobby_refresh(void);

/* PS4NX room chat (the Room tab and the in-game toast). */
#define RUNTIME_CHAT_MAX_LINES 40
typedef struct {
    char name[48];
    char text[256];
    int mine;   /* sent by this player */
    int system; /* a note from the port, not a player's line */
    int note;   /* PS4NX: a note to or from a friend (shown bigger) */
} RuntimeChatLine;
/* The latest lines, oldest first; returns how many. `generation` changes whenever a line arrives. */
int runtime_chat_lines(RuntimeChatLine *out, int capacity, unsigned long long *generation);
/* PS4NX: the latest notes to and from friends (name: the friend; mine: sent), oldest first; returns how many. */
int runtime_note_lines(RuntimeChatLine *out, int capacity);
/* PS4NX: keeps the notes going while the game is not online (its own lobby connection); call every frame. */
void runtime_notes_pump(void);
/* 1 inside an online room; names gets up to 4 players' names ("Name (H)" for the host). */
int runtime_chat_room(char names[4][48], int *count);
/* Sends one line (up to 120 characters) to the room; 0 outside a room. */
int runtime_chat_send(const char *text);
/* PS4NX: a note to an online friend; 0 when online play is not connected. */
int runtime_note_send(const char *account, const char *name, const char *text);

#ifdef __cplusplus
}
#endif

#endif
