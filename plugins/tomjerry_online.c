#include <stdarg.h>
#include "psx_modrb.h"
#include "gpu.h"
extern void psx_dispatch_call(struct CPUState* cpu, uint32_t addr, uint32_t return_addr);
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "cpu_state.h"
#include "mod_plugins.h"
#include "mod_memory.h"
#include "tj_online.h"
#include "tomjerry_state.h"
#include <zlib.h>
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#endif

/* Tom and Jerry in House Trap - two to four players online (ported from the Toy Story
 * Racer recomp's online play).
 *
 * The game's own two-player mode runs on both PCs, from the same state: when
 * the other player joins, the host measures the network delay, sends its save
 * state, then every frame each PC sends the buttons of its own player (host =
 * port 1 = Jerry, the one who joins = port 2 = Tom) and the game advances only
 * with both players' buttons of that frame, taken a few frames late so the
 * network has time to bring them (or, with the rollback option, at once, going
 * back when a guess was wrong). The PlayStation side computes exactly the same
 * on both PCs from the same state and buttons; a checksum of the main RAM is
 * compared every two seconds to catch a split.
 *
 * Started by the ONLINE line of the main menu or, for tests, by the
 * environment: TJ_ONLINE=host|join, TJ_ONLINE_ADDR (join), TJ_ONLINE_PORT,
 * TJ_ONLINE_DELAY (frames; default: measured from the ping). A host waiting
 * for a player announces itself on the local networks (UDP port + 1), so the
 * join window can list it. */

#define STATE_SLOT     12            /* the runtime's own slot past the user's 12 (SAVESTATE_PROTOCOL_SLOT): the start, never theirs */
#define MIN_DELAY      2
#define MAX_DELAY      16
#define RING           64            /* frames of buttons kept */
#define CHECK_EVERY    120           /* frames between RAM checksums */
#define PINGS          8             /* round trips measured before the start */
#define FRAME_MS       17            /* a frame, rounded up (60 Hz; 50 Hz is slower) */
#define CONNECT_MS     15000         /* join: give up when the host does not answer */
#define MAGIC          0x4F4A4D54u   /* "TMJO" */
#define BEACON_MAGIC   0x424A4D54u   /* "TMJB" */
#if defined(PSX_PORT) && defined(PSX_NO_DEBUG_TOOLS)
#define VERSION        130u   /* the ported code keeps another clock: in the menus it parts from the usual build */
#else
#define VERSION        27u
#endif

enum { ROLE_NONE, ROLE_HOST, ROLE_JOIN };
enum { ST_OFF, ST_WAIT, ST_PING, ST_SAVE, ST_SEND, ST_DRAIN, ST_RELOAD, ST_LOAD, ST_PLAY, ST_DEAD };
enum { MSG_HELLO = 1, MSG_STATE = 2, MSG_PAD = 3, MSG_CHECK = 4,
       MSG_PING = 5, MSG_PONG = 6, MSG_DELAY = 7, MSG_SETTINGS = 8, MSG_MARGIN = 9,
       MSG_SESSION = 10, MSG_RESYNC = 11,
       MSG_NAME = 12, MSG_ROOM = 13, MSG_GONE = 14, MSG_KEEP = 15, MSG_CAST = 16,
       MSG_LOAD = 17 };

/* The host is in the middle: the others are connected to it alone. More than two
 * are tomjerry_four.c's match. */
#define MAX_PLAYERS    4
#define NAME_CAP       16
static char s_names[MAX_PLAYERS][NAME_CAP];   /* by slot; as they came, UTF-8 */
/* The session's players as the game has them: its first is s_order.slot[0].. The same as
 * the slots until someone leaves; then the others move up, between two matches. */
static struct { int32_t n, slot[MAX_PLAYERS]; } s_order;
static PSXModPad s_extra[2];                  /* the buttons of the game's third and fourth */
static const char* s_test_name;
static const char* own_name(void) { return s_test_name ? s_test_name : psx_mod_player_name(); }
static uint32_t s_gone[MAX_PLAYERS];          /* by slot: the first frame without it + 1; 0: it is here */
static int s_autostart = 0;                   /* tests: the host starts with this many; 0: START */
static int s_start_wanted;
#define MAX_PEERS      (MAX_PLAYERS - 1)

typedef struct {
    uint32_t frame, slot;
    PSXModPad pad;
} PadMsg;

typedef struct {   /* the room announcement */
    uint32_t magic, version, port, game;
    char name[32];
} Beacon;

static int s_role, s_state, s_delay = 3, s_delay_fixed;
static int s_view = -1;             /* split screen: the view shown, -1 both */
static int s_failed;                /* the last session ended badly */
static char s_peer_addr[64] = "127.0.0.1";
static int s_port = TJ_ONLINE_PORT;
static char s_message[256] = "";
static uint32_t s_game;             /* this game's code, to refuse another version */
static int s_slot;                  /* this PC's player: 0 the host, 1.. in the order they joined */
static int s_slots = 2;             /* players in the session */
static int s_join_loading;          /* join: the host's state is loading */
static uint8_t* s_send_data;        /* host: the state being sent, loaded once it has gone */
static size_t s_send_size;
static unsigned long s_send_start;
/* Each start state begins an epoch, carried with every player's buttons
 * (slot | epoch << 8): buttons still on the way from before a resync are
 * dropped, not taken for the new frames. */
static uint32_t s_epoch;
#define PAD_TAG(slot) ((uint32_t)(slot) | (s_epoch << 8))
static int tag_ok(uint32_t tag) { return (tag >> 8) == (s_epoch & 0xFFFFFFu) && (tag & 0xFFu) < MAX_PLAYERS; }
static int s_state_in;              /* join: a new start state from the host is here */
static int s_keep;                  /* the games differ: in a match all go on, each with its own (the host's choice) */
static int s_resync_wanted;         /* host: the games differ, send the state again */
static unsigned long s_resync_at;
static int s_rb_refused;              /* a rollback could not be made: waiting for the host's game */
#if defined(_WIN32)
typedef struct {                    /* another PC (the host's: those who joined; theirs: the host) */
    SOCKET sock;
    uint32_t ip;                    /* its address (network order) */
    uint8_t* rx;                    /* receive buffer */
    size_t rx_len, rx_cap;
    uint8_t* tx;                    /* send queue: what the network has not taken yet */
    size_t tx_len, tx_cap, tx_off;
    int slot;                       /* its player */
    int ready;                      /* hello and settings checked */
    uint32_t cast;                  /* its files of characters (tj_cast_files) */
    char name[NAME_CAP];
    struct sockaddr_in udp;         /* where its UDP comes from (host: learned) */
    int udp_ok;
    uint32_t peer_ms, peer_ms_at;   /* its last send time, and when it came */
    int bonus;                      /* lockstep: frames more it asks for */
    float ahead;                    /* rollback: frames it runs past its confirmed ones */
    uint32_t early;                 /* rollback: how early each player's buttons come there (early_pack) */
    int pongs;
    DWORD rtt_max;
    uint32_t rbc[8], rbc_f[8];      /* rollback: its checksums */
    uint32_t rbm[8];                /* and those of what counts in the match */
    int differs;                     /* checks in a row that did not agree */
    uint32_t check, check_frame;    /* lockstep: its checksum */
    int check_ok;
} Peer;
static Peer s_peer[MAX_PEERS];
static int s_npeers;
static SOCKET s_listen = INVALID_SOCKET;
static SOCKET s_pending = INVALID_SOCKET;   /* join: the connect in progress */
static SOCKET s_beacon = INVALID_SOCKET;
static DWORD s_connect_start, s_next_try, s_next_beacon;
static DWORD s_ping_sent[PINGS];
static int s_pings_sent;
static CRITICAL_SECTION s_req_lock;
#endif
/* requests from other threads (the join window) */
static volatile int s_req;          /* 0 none, 1 host, 2 join, 3 cancel */
static char s_req_addr[64];
static int s_req_port;

static uint32_t s_frame;             /* lockstep frame */
static PSXModPad s_pad[MAX_PLAYERS][RING];    /* every player's buttons, this PC's too */
static uint32_t s_have[MAX_PLAYERS][RING];    /* frame number + 1 stored at each slot */
static uint32_t s_at[MAX_PLAYERS][RING];      /* test (TJ_ONLINE_LAG ms): when they count as arrived */
static uint32_t s_newest[MAX_PLAYERS];        /* newest frame + 1 stored, per player */
/* Rollback play (TJ_ONLINE_RB on every PC): this PC plays each frame at
 * once, with the other players' buttons when they are here and a guess (the
 * last ones known) when they are not; when the real ones arrive and differ,
 * the machine goes back to that frame (psx_modrb) and replays up to now. */
#define RB_WINDOW      10   /* frames this PC may run past the others' last confirmed buttons */
/* Frames this PC's own buttons are late in rollback play, so most of the
 * other's arrive in time: a frame replayed costs about 6 ms, and replaying
 * two or more in one picture's time (16.7 ms) shows as a hitch. From the
 * host's delay (the same on both PCs): 2 near, up to 4 far. */
static int s_rb_local = 2, s_ping_delay = MIN_DELAY + 1;
#define RB_LOCAL_DELAY s_rb_local
static int s_local_learnt;           /* s_rb_local comes from this session */
#define RB_LOCAL_MOST 5
static int s_rb;                       /* rollback play is on */
static uint32_t s_rb_confirmed;        /* the frames below were played with the real buttons */
static PSXModPad s_used[MAX_PLAYERS][RING];   /* the buttons each frame was played with */
static uint32_t s_used_tag[RING];      /* frame + 1 */
static PSXModPad s_last[MAX_PLAYERS];  /* the newest real buttons known (the guess) */
static uint32_t s_last_frame[MAX_PLAYERS];
extern int psx_audio_out_stats(double* fill_ms, double* target_ms, uint64_t* underruns, uint64_t* overflow_drops, double* correction, int* legacy, int* host_rate);
static uint32_t s_rb_rollbacks, s_rb_deepest, s_rb_stalls, s_rb_guessed, s_rb_slowed;
static float s_rb_ahead_avg;           /* frames past the confirmed ones, here */
static uint32_t s_rbc_mine[8], s_rbm_mine[8], s_rbc_mine_f[8], s_rbc_sent;
static uint32_t s_check_frame, s_check_mine;
static int s_check_mine_ok;
static uint32_t s_crc, s_crc_next, s_crc_frame;   /* the check in progress (ram_checksum_part) */
/* The buttons also go by UDP, each packet with one player's last UDP_FRAMES
 * frames: a lost packet costs nothing (the next one brings its frames again)
 * and TCP's resend after a loss -- a stall of a fifth of a second or more on
 * a home connection -- no longer holds the game. The TCP copy stays, for
 * networks that let no UDP through. */
#define UDP_FRAMES   16
#define UDP_MAGIC    0x554A4D54u   /* "TMJU" */
typedef struct {
    uint32_t magic, slot;             /* whose buttons */
    uint32_t newest, have;            /* frames newest-UDP_FRAMES+1 .. newest; bit i: pad[i] is known */
    uint32_t sent_ms, echo_ms, hold_ms;   /* round trip: the receiver's last time, held here */
    uint32_t ask_lead;                /* frames more the sender asks for: it had to wait */
    PSXModPad pad[UDP_FRAMES];
} UdpPads;
#if defined(_WIN32)
static SOCKET s_udp = INVALID_SOCKET;
#endif
static uint32_t s_last_sent;       /* the newest frame whose buttons were sent */
static int s_send_delay;           /* frames ahead this PC sends its buttons (adapts) */
static uint32_t s_delay_drop_at;   /* not lowered before this time */
static float s_rtt_est;            /* round trip, ms (decaying maximum) */
static int s_loss_bonus;           /* frames more this PC asks for after its waits, fading */
static uint32_t s_loss_bonus_drop_at;
/* the connection's log (tj_online.log): waits, round trip, delay */
static uint32_t s_stat_start, s_stat_waits, s_stat_wait_ms, s_stat_wait_max, s_stat_udp, s_stat_frames;
/* this PC's own time per frame (from the end of one lockstep step to the
 * start of the next: the game, the drawing, the pacing), in ms */
static double s_work_sum, s_work_max, s_prev_exit;
static uint32_t s_work_n, s_work_over18, s_work_over21;

#define PACKAGE "tomjerry.widescreen"
static int s_cast_same;             /* every PC has the same files of characters of its own (tomjerry_cast.c) */
uint32_t tj_cast_files(void);
static int s_hide;                  /* each player sees their own view only (the host's choice) */
static int s_hide_choice = -1;      /* chosen in the menu; -1: the launcher's option */
#define MATCH_CODE_AT 0x8003D64Cu       /* GAME.OVL, the match loop: there when a match is on */
#define MATCH_CODE    0x0C00F66Du
#define MENU_CODE_AT  0x80041680u       /* FRONTEND.OVL over it (the loop's code stays in memory below) */
#define MENU_CODE     0x0C012865u
static int in_match(void) {
    return psx_mod_read_word(MATCH_CODE_AT) == MATCH_CODE && psx_mod_read_word(MENU_CODE_AT) != MENU_CODE;
}
/* {address, bytes}: what measures the PC's own time, not the game's -- a
 * replay or another PC takes other time: the Psy-Q VSync's last line counter
 * and its own count, and the game's frame timings (what VSync and DrawSync
 * returned, written at 0x8003D7E8.. and never read) */
/* ...and libcd's last drive status (the music streams keep the emulated
 * drive busy for as long as each PC's timing makes it); libgpu's time-out
 * watch: the deadline (VSync count + 960) and how long it waited */
static const uint32_t k_skip[][2] = { {0x8003BD20u, 4u}, {0x800332ECu, 4u}, {0x80033308u, 4u}, {0x8006B41Cu, 4u}, {0x8002AB70u, 4u}, {0x80033898u, 8u}, {0x80032820u, 0xA00u}, {0x806F8000u, 0x8000u}, {0x8002B070u, 0xFB0u}, {0, 0} };
/* the last three: vertices on their way to be drawn, by the native renderer not there; the interrupts' own
 * stack (up to 0x8002C020, as libetc set it up at 0x8002B044): what past calls left there */
static int hide_wanted(void);
static void view_session(int on);
static int in_match(void);
/* this PC's player in the game's order */
static int me(void) {
    for (int i = 0; i < s_order.n; ++i) if (s_order.slot[i] == s_slot) return i;
    return s_slot;
}
static int s_view_next = -1; /* ... from the next picture on */
static int s_view_left;      /* the session ended in a match: the view stays as it was until that closes */

static int env_on(const char* name) {   /* set and not empty */
    const char* v = getenv(name);
    return v && v[0];
}

/* rollback play chosen (mod option; TJ_ONLINE_RB=1/0 overrides, for tests) */
static int rb_wanted(void) {
    const char* e = getenv("TJ_ONLINE_RB");
    char v[16];
    if (e && e[0]) return e[0] != '0';
    return psx_mod_option_value(PACKAGE, "online", "netcode", v, sizeof v) && strcmp(v, "rollback") == 0;
}

static void say(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_message, sizeof s_message, fmt, ap);
    va_end(ap);
    fprintf(stdout, "TOMJERRY ONLINE: %s\n", s_message);
    fflush(stdout);
    FILE* f = fopen("tj_online.log", "a");
    if (f) {
#if defined(_WIN32)
        SYSTEMTIME t;
        GetLocalTime(&t);
        fprintf(f, "%02u:%02u:%02u %s\n", t.wHour, t.wMinute, t.wSecond, s_message);
#else
        fprintf(f, "%s\n", s_message);
#endif
        fclose(f);
    }
}

/* ---- state for the menus ---------------------------------------------- */

int tj_online_status(void) {
    switch (s_state) {
    case ST_WAIT: return s_role == ROLE_HOST ? TJ_ONLINE_WAITING : TJ_ONLINE_CONNECTING;
    case ST_PING: case ST_SAVE: case ST_SEND: case ST_DRAIN: case ST_RELOAD: case ST_LOAD: return TJ_ONLINE_STARTING;
    case ST_PLAY: return TJ_ONLINE_PLAYING;
    case ST_DEAD: return s_failed ? TJ_ONLINE_FAILED : TJ_ONLINE_OFF;
    default: return TJ_ONLINE_OFF;
    }
}

const char* tj_online_message(void) { return s_message; }
int tj_online_is_host(void) { return s_role == ROLE_HOST; }

#if defined(_WIN32)
static int net_ready(void) {
    static int s_ok = -1;
    if (s_ok < 0) {
        WSADATA wsa;
        s_ok = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }
    return s_ok;
}

static void request(int what, const char* addr, int port) {
    EnterCriticalSection(&s_req_lock);
    if (addr) snprintf(s_req_addr, sizeof s_req_addr, "%s", addr);
    s_req_port = port > 0 && port < 65536 ? port : TJ_ONLINE_PORT;
    s_req = what;
    LeaveCriticalSection(&s_req_lock);
}
#endif

void tj_online_host(int port) {
#if defined(_WIN32)
    request(1, NULL, port);
#else
    (void)port;
#endif
}

void tj_online_join(const char* addr, int port) {
#if defined(_WIN32)
    request(2, addr, port);
#else
    (void)addr; (void)port;
#endif
}

void tj_online_cancel(void) {
#if defined(_WIN32)
    request(3, NULL, 0);
#endif
}

/* the disc this build is made for (the disc projects get their own id):
 * both PCs need the same one */
static uint32_t game_code_hash(void) {
    const char* disc = "SLES-03181";
    uint32_t h = 2166136261u;
    for (const char* c = disc; *c; c++) { h ^= (uint8_t)*c; h *= 16777619u; }
    return h ^ (uint32_t)!tj_big_memory();              /* (another heap: the two games could not be in step) */
}

#if defined(_WIN32)
static void close_sock(SOCKET* s) {
    if (*s != INVALID_SOCKET) closesocket(*s);
    *s = INVALID_SOCKET;
}

static void peer_close(Peer* p) {
    close_sock(&p->sock);
    p->rx_len = 0;
    p->tx_len = p->tx_off = 0;
    p->udp_ok = 0;
    p->ready = 0;
    p->name[0] = 0;
}

/* end the session; failed: tell the menu something went wrong */
static void close_all(int failed, const char* why) {
    const int was_on = s_state != ST_OFF && s_state != ST_DEAD;
    for (int i = 0; i < MAX_PEERS; ++i) peer_close(&s_peer[i]);
    s_npeers = 0;
    close_sock(&s_listen);
    close_sock(&s_pending);
    close_sock(&s_beacon);
    close_sock(&s_udp);
    psx_modrb_disable();
    s_failed = failed;
    s_state = ST_DEAD;
    s_view_left = s_view >= 0 && in_match();
    if (!s_view_left) s_view = -1;
    s_join_loading = 0;
    s_slot = 0;
    s_slots = 2;
    if (!s_view_left) view_session(0);
    {   /* this PC alone again */
        extern int g_psx_mod_lockstep, g_cdrom_savestate_boost_off;
        g_psx_mod_lockstep = 0;
        g_cdrom_savestate_boost_off = 0;
    }
    if (was_on || failed) say("%s (frame %u)", why, s_frame);
}

/* Send what the network takes now, never waiting: a wait here stopped the
 * game (the start state over a slow upload took seconds, and two PCs both
 * waiting on full buffers never woke). 0 when the connection broke. */
static int flush(Peer* p) {
    while (p->tx_off < p->tx_len) {
        const size_t left = p->tx_len - p->tx_off;
        int n = send(p->sock, (const char*)p->tx + p->tx_off, (int)(left > 65536 ? 65536 : left), 0);
        if (n == SOCKET_ERROR) return WSAGetLastError() == WSAEWOULDBLOCK;
        p->tx_off += (size_t)n;
    }
    p->tx_off = p->tx_len = 0;
    return 1;
}

static int tx_pending(void) {
    for (int i = 0; i < s_npeers; ++i) if (s_peer[i].tx_len > s_peer[i].tx_off) return 1;
    return 0;
}

#define TX_MAX (64u << 20)   /* a PC that takes nothing for this long is gone */
static int send_all(Peer* p, const void* data, size_t len) {
    if (p->sock == INVALID_SOCKET) return 0;
    if (p->tx_off && p->tx_off == p->tx_len) p->tx_off = p->tx_len = 0;
    if (p->tx_len + len > p->tx_cap) {
        if (p->tx_off) {   /* drop what was sent */
            memmove(p->tx, p->tx + p->tx_off, p->tx_len - p->tx_off);
            p->tx_len -= p->tx_off; p->tx_off = 0;
        }
        if (p->tx_len + len > TX_MAX) return 0;
        if (p->tx_len + len > p->tx_cap) {
            size_t cap = p->tx_cap ? p->tx_cap : 65536;
            while (cap < p->tx_len + len) cap *= 2;
            uint8_t* n = (uint8_t*)realloc(p->tx, cap);
            if (!n) return 0;
            p->tx = n; p->tx_cap = cap;
        }
    }
    memcpy(p->tx + p->tx_len, data, len);
    p->tx_len += len;
    return flush(p);
}

static int send_msg(Peer* p, uint32_t type, const void* body, uint32_t len) {
    uint32_t head[2] = { type, len };
    return send_all(p, head, sizeof head) && (!len || send_all(p, body, len));
}

/* to every other PC; 0 when a connection broke */
static int send_msg_all(uint32_t type, const void* body, uint32_t len) {
    int ok = 1;
    for (int i = 0; i < s_npeers; ++i) ok &= send_msg(&s_peer[i], type, body, len);
    return ok;
}

/* Read what has arrived; 0 when the connection is gone. */
static int pump(Peer* p) {
    for (;;) {
        if (p->rx_len + 65536 > p->rx_cap) {
            size_t cap = p->rx_cap ? p->rx_cap * 2 : 1u << 20;
            while (p->rx_len + 65536 > cap) cap *= 2;
            uint8_t* n = (uint8_t*)realloc(p->rx, cap);
            if (!n) return 0;
            p->rx = n; p->rx_cap = cap;
        }
        int n = recv(p->sock, (char*)p->rx + p->rx_len, 65536, 0);
        if (n == 0) return 0;
        if (n == SOCKET_ERROR) return WSAGetLastError() == WSAEWOULDBLOCK;
        p->rx_len += (size_t)n;
    }
}

/* the next whole message, if one has arrived (consumed by message_done) */
static int message(Peer* p, uint32_t* type, uint8_t** body, uint32_t* len) {
    if (p->rx_len < 8) return 0;
    uint32_t t, l;
    memcpy(&t, p->rx, 4); memcpy(&l, p->rx + 4, 4);
    if (p->rx_len < 8u + l) return 0;
    *type = t; *body = p->rx + 8; *len = l;
    return 1;
}

static void message_done(Peer* p, uint32_t len) {
    memmove(p->rx, p->rx + 8 + len, p->rx_len - 8 - len);
    p->rx_len -= 8 + len;
}

static void nonblocking(SOCKET s) {
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
}

static Peer* peer_of_slot(int slot) {
    for (int i = 0; i < s_npeers; ++i) if (s_peer[i].slot == slot) return &s_peer[i];
    return NULL;
}

/* ---- the room announcement ---------------------------------------------- */

static void beacon_send_to(uint32_t addr_be, const Beacon* b) {
    struct sockaddr_in to;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons((u_short)(TJ_ONLINE_PORT + 1));
    to.sin_addr.s_addr = addr_be;
    sendto(s_beacon, (const char*)b, sizeof *b, 0, (struct sockaddr*)&to, sizeof to);
}

/* every second while waiting: to every network this PC is on (a VPN such as
 * Radmin is its own network; the plain broadcast goes out on one only) */
static void beacon_tick(void) {
    if ((int)(GetTickCount() - s_next_beacon) < 0) return;   /* not yet */
    s_next_beacon = GetTickCount() + 1000;
    if (s_beacon == INVALID_SOCKET) {
        s_beacon = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s_beacon == INVALID_SOCKET) return;
        BOOL on = TRUE;
        setsockopt(s_beacon, SOL_SOCKET, SO_BROADCAST, (const char*)&on, sizeof on);
    }
    if (!s_game) s_game = game_code_hash();
    Beacon b;
    memset(&b, 0, sizeof b);
    b.magic = BEACON_MAGIC; b.version = VERSION; b.port = (uint32_t)s_port; b.game = s_game;
    DWORD n = sizeof b.name;
    if (!GetComputerNameA(b.name, &n)) snprintf(b.name, sizeof b.name, "Tom and Jerry");
    beacon_send_to(htonl(INADDR_BROADCAST), &b);
    beacon_send_to(htonl(INADDR_LOOPBACK), &b);   /* a second copy on this PC */

    ULONG size = 16384;
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    IP_ADAPTER_ADDRESSES* list = (IP_ADAPTER_ADDRESSES*)malloc(size);
    if (!list) return;
    ULONG r = GetAdaptersAddresses(AF_INET, flags, NULL, list, &size);
    if (r == ERROR_BUFFER_OVERFLOW) {
        free(list);
        list = (IP_ADAPTER_ADDRESSES*)malloc(size);
        if (!list) return;
        r = GetAdaptersAddresses(AF_INET, flags, NULL, list, &size);
    }
    if (r != NO_ERROR) { free(list); return; }
    for (IP_ADAPTER_ADDRESSES* a = list; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (IP_ADAPTER_UNICAST_ADDRESS* u = a->FirstUnicastAddress; u; u = u->Next) {
            const struct sockaddr_in* in = (const struct sockaddr_in*)u->Address.lpSockaddr;
            if (in->sin_family != AF_INET) continue;
            const unsigned bits = u->OnLinkPrefixLength;
            if (bits == 0 || bits >= 31) continue;
            const uint32_t mask = 0xFFFFFFFFu << (32 - bits);
            beacon_send_to(htonl(ntohl(in->sin_addr.s_addr) | ~mask), &b);
        }
    }
    free(list);
}

/* ---- starting and ending ------------------------------------------------ */

static void start_host(int port) {
    close_all(0, "starting a new session");
    s_role = ROLE_HOST;
    s_port = port;
    s_frame = 0;
    if (!net_ready()) { close_all(1, "the network is not available"); return; }
    s_listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)s_port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s_listen, (struct sockaddr*)&a, sizeof a) != 0 || listen(s_listen, MAX_PEERS) != 0) {
        close_all(1, "the port is busy (another game is hosting?)");
        return;
    }
    u_long on = 1;
    ioctlsocket(s_listen, FIONBIO, &on);
    s_udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_udp != INVALID_SOCKET) {
        if (bind(s_udp, (struct sockaddr*)&a, sizeof a) != 0) close_sock(&s_udp);
        else ioctlsocket(s_udp, FIONBIO, &on);
    }
    s_next_beacon = GetTickCount();
    s_state = ST_WAIT;
    s_start_wanted = 0;
    memset(s_names, 0, sizeof s_names);
    snprintf(s_names[0], NAME_CAP, "%s", own_name());
    say("waiting for players on port %d", s_port);
}

static void start_join(const char* addr, int port) {
    close_all(0, "starting a new session");
    s_role = ROLE_JOIN;
    s_port = port;
    s_frame = 0;
    snprintf(s_peer_addr, sizeof s_peer_addr, "%s", addr);
    if (!net_ready()) { close_all(1, "the network is not available"); return; }
    s_connect_start = s_next_try = GetTickCount();
    s_state = ST_WAIT;
    memset(s_names, 0, sizeof s_names);
    say("looking for the host at %s:%d", s_peer_addr, s_port);
}

static void take_request(void) {
    if (!s_req) return;
    EnterCriticalSection(&s_req_lock);
    const int what = s_req;
    char addr[64];
    snprintf(addr, sizeof addr, "%s", s_req_addr);
    const int port = s_req_port;
    s_req = 0;
    LeaveCriticalSection(&s_req_lock);
    if (what == 1) start_host(port);
    else if (what == 2) start_join(addr, port);
    else close_all(0, "left the online game");
}

/* The mod options that change how the game runs: both PCs need the same,
 * or their games part (the others -- picture, HUD, sound -- may differ). */
static char s_mismatch[32];   /* the option the other PC has otherwise */

/* the own levels and the texts of the levels: every file's path and bytes */
static uint32_t files_hash(const char* dir, const char* rel, uint32_t sum) {
    char path[1200];
    WIN32_FIND_DATAA d;
    snprintf(path, sizeof path, "%s/%s*", dir, rel);
    HANDLE h = FindFirstFileA(path, &d);
    if (h == INVALID_HANDLE_VALUE) return sum;
    do {
        if (d.cFileName[0] == '.') continue;
        char sub[600];
        snprintf(sub, sizeof sub, "%s%s%s", rel, d.cFileName, d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? "/" : "");
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { sum = files_hash(dir, sub, sum); continue; }
        const char* dot = strrchr(d.cFileName, '.');
        /* only what the game reads in play: the texts and the models (the book's
         * picture, editor leftovers and backups may differ) */
        if (!dot || (_stricmp(dot, ".txt") && _stricmp(dot, ".s3d"))) continue;
        uint32_t c = 2166136261u;
        for (const char* k = sub; *k; ++k) c = (c ^ (uint8_t)(*k >= 'A' && *k <= 'Z' ? *k + 32 : *k)) * 16777619u;
        snprintf(path, sizeof path, "%s/%s", dir, sub);
        FILE* f = fopen(path, "rb");
        if (!f) continue;
        static uint8_t b[65536];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f)) > 0) for (size_t i = 0; i < n; ++i) if (b[i] != '\r') c = (c ^ b[i]) * 16777619u;
        fclose(f);
        sum += c;   /* in any order */
    } while (FindNextFileA(h, &d));
    FindClose(h);
    return sum;
}

void tj_settings_pad(PSXModPad* mine);   /* tomjerry_settings.c: a page open on this PC takes the buttons */
int tj_cast_swapped(void);   /* tomjerry_cast.c: the first pad moves Tom */
#define SETTINGS_CAP 720
static void game_settings(char* out, size_t cap) {
    static const struct { const char* label; const char* id; } feats[] = {
        { "WIDESCREEN", "widescreen" }, { "60 FPS", "sixty-fps" }, { "NATIVE RENDERER", "native-renderer" },
        { "INSTANT LOADING", "instant-loading" }, { "LEVEL TEXTS", "level-text" }, { "ALLROOMS", "allrooms" },
        { "OPEN HOUSE", "open-house" }, { "RANDOM ITEMS", "random-items" }, { "UNLOCK LEVELS", "unlock-levels" },
        { "PAUSE MENU", "pause-menu" }, { "BIG MEMORY", "big-memory" }, { "CHARACTERS", "characters" },
        /* not compared: what only changes the picture, the words or what one
         * PC shows alone (credits, Italian text, Vulkan or OpenGL), and the
         * netcode -- the host's is used by all */
    };
    size_t n = 0;
    for (size_t i = 0; i < sizeof feats / sizeof *feats && n < cap; ++i)
        n += (size_t)snprintf(out + n, cap - n, "%s=%d;", feats[i].label, psx_mod_feature_active(PACKAGE, feats[i].id));
    char v[32] = "-";
    if (!psx_mod_feature_active(PACKAGE, "widescreen") || !psx_mod_option_value(PACKAGE, "widescreen", "frame_rate", v, sizeof v)) snprintf(v, sizeof v, "-");
    const char* tj_data_folder(void);
    char dir[1100];
    snprintf(dir, sizeof dir, "%s/RESOURCE/LEVELS", tj_data_folder());
    const uint32_t files = psx_mod_feature_active(PACKAGE, "level-text") && tj_data_folder()[0] ? files_hash(dir, "", 1u) : 0u;
    if (n < cap) snprintf(out + n, cap - n, "FRAME RATE=%s;LEVEL FILES=%08X;", v, files);
}

/* a connection is up: say hello, with this PC's settings */
static void peer_open(Peer* p, SOCKET sock) {
    memset(&p->udp, 0, sizeof p->udp);
    p->sock = sock;
    nonblocking(sock);
    p->rx_len = 0;
    p->tx_len = p->tx_off = 0;
    p->ready = 0;
    p->udp_ok = 0;
    p->cast = 0;
    p->ip = 0;
    {
        struct sockaddr_in a;
        int len = sizeof a;
        if (getpeername(sock, (struct sockaddr*)&a, &len) == 0) { p->ip = a.sin_addr.s_addr; p->udp = a; }
    }
    s_game = game_code_hash();
    uint32_t hello[3] = { MAGIC, VERSION, s_game };
    send_msg(p, MSG_HELLO, hello, sizeof hello);
    char name[NAME_CAP] = {0};
    snprintf(name, 13, "%s", own_name());
    send_msg(p, MSG_NAME, name, sizeof name);
    char settings[SETTINGS_CAP];
    game_settings(settings, sizeof settings);
    const uint32_t cast = tj_cast_files();
    send_msg(p, MSG_CAST, &cast, 4);
    send_msg(p, MSG_SETTINGS, settings, (uint32_t)strlen(settings) + 1u);
}

/* the session's per-game values, before the first frame */
static void session_reset(void) {
    s_rb_refused = 0;
    s_local_learnt = 0;
    {   /* The same timing on every PC: the runtime's host enhancements that
         * make PCs part are off, as under the framework's own netplay (idle
         * skip, the sound's catch-up drop, turbo loads, FMV skip -- with idle
         * skip on, the PCs' clocks drifted a few cycles apart, the disc's
         * reads and from them the voices and the sound chip followed, and the
         * games parted); and the disc's post-load boost (applied at each host
         * present). TJ_ONLINE_HOSTENH / TJ_ONLINE_CDBOOST: tests, left on. */
        extern int g_psx_mod_lockstep, g_cdrom_savestate_boost_off;
        g_psx_mod_lockstep = !env_on("TJ_ONLINE_HOSTENH");
        g_cdrom_savestate_boost_off = !env_on("TJ_ONLINE_CDBOOST");
    }
    s_mismatch[0] = 0;
    s_epoch = 0;
    s_state_in = 0;
    s_resync_wanted = 0;
    s_resync_at = 0;
    s_pings_sent = 0;
    s_crc_next = 0;   /* no check left over from an earlier session */
    s_rb = rb_wanted();
    s_rb_confirmed = 0;
    s_last_sent = 0;
    s_rtt_est = 0.0f;
    s_loss_bonus = 0;
    s_prev_exit = 0.0;
    s_work_sum = s_work_max = 0.0;
    s_work_n = s_work_over18 = s_work_over21 = 0;
    s_stat_start = GetTickCount();
    s_stat_waits = s_stat_wait_ms = s_stat_wait_max = s_stat_udp = s_stat_frames = 0;
    s_check_mine_ok = 0;
    for (int i = 0; i < MAX_PEERS; ++i) {
        Peer* p = &s_peer[i];
        p->peer_ms = p->peer_ms_at = 0;
        p->bonus = 0; p->ahead = 0.0f;
        p->pongs = 0; p->rtt_max = 0;
        p->check_ok = 0;
        memset(p->rbc_f, 0, sizeof p->rbc_f); p->differs = 0;
    }
}

/* the players this session has, and this PC's */
static void session_players(int slots, int slot) {
    s_slots = slots;
    s_slot = slot;
    memset(s_gone, 0, sizeof s_gone);
    s_order.n = slots;                       /* (the state the host sends says the same) */
    for (int i = 0; i < MAX_PLAYERS; ++i) s_order.slot[i] = i;
    g_tj_four.n = slots;
    s_view = s_hide ? slot : -1;
    view_session(s_hide);
}

static int hide_wanted(void) {
    char v[16];
    if (env_on("TJ_ONLINE_HIDE")) return 1;   /* test */
    if (s_hide_choice >= 0) return s_hide_choice;
    return psx_mod_option_value(PACKAGE, "online", "opponent_view", v, sizeof v) && strcmp(v, "hidden") == 0;
}

static int keep_wanted(void) {
    char v[16];
    return psx_mod_option_value(PACKAGE, "online", "resync", v, sizeof v) && !strcmp(v, "after");
}
/* host: the option can change in a match too: everybody hears it. The others do not see it */
static void keep_tick(void) {
    psx_mod_option_hide(PACKAGE, "online", "resync", s_role == ROLE_JOIN && s_state != ST_OFF && s_state != ST_DEAD);
    if (s_role != ROLE_HOST || s_state != ST_PLAY || s_keep == keep_wanted()) return;
    const uint32_t k = (uint32_t)(s_keep = keep_wanted());
    send_msg_all(MSG_KEEP, &k, 4);
    say("if the games differ: %s", k ? "each goes on with its own" : "at once from the host's");
}

/* host: the players here are the session's; tell each its player */
static void session_begin(void) {
    close_sock(&s_listen);
    close_sock(&s_beacon);
    session_reset();
    s_hide = hide_wanted();
    s_keep = keep_wanted();
    const uint32_t cast = tj_cast_files();
    s_cast_same = cast != 0;
    for (int i = 0; i < s_npeers; ++i) s_cast_same &= s_peer[i].cast == cast;
    if (cast) say("the characters of one's own: %s", s_cast_same ? "every PC has them" : "not on every PC, left out");
    for (int i = 0; i < s_npeers; ++i) {
        uint32_t body[4] = { (uint32_t)(i + 1), (uint32_t)(s_npeers + 1), (uint32_t)s_hide | (uint32_t)s_keep << 1 | (uint32_t)s_cast_same << 2, (uint32_t)s_rb };
        s_peer[i].slot = i + 1;
        send_msg(&s_peer[i], MSG_SESSION, body, sizeof body);
    }
    session_players(s_npeers + 1, 0);
    s_state = ST_PING;
    say("%d players: starting", s_slots);
}

/* how many can play together: more than two need the 8 MB and the characters' files */
static int room_for(void) {
    const char* tj_data_folder(void);
    return tj_big_memory() && tj_data_folder()[0] && psx_mod_feature_active(PACKAGE, "characters") ? MAX_PLAYERS : 2;
}
/* host: who is here, to all */
static void room_send(void) {
    uint8_t b[4 + sizeof s_names];
    const uint32_t n = (uint32_t)s_npeers + 1u;
    memset(s_names, 0, sizeof s_names);
    snprintf(s_names[0], NAME_CAP, "%s", own_name());
    for (int i = 0; i < s_npeers; ++i) snprintf(s_names[i + 1], NAME_CAP, "%s", s_peer[i].name);
    for (int i = 1; i < (int)n; ++i)          /* two of the same name: numbered */
        for (int k = 0, c = 2; k < i; ++k) if (!strcmp(s_names[i], s_names[k])) {
            char t[NAME_CAP];
            snprintf(t, sizeof t, "%.*s %d", NAME_CAP - 3, i <= s_npeers ? s_peer[i - 1].name : "", c++);
            memcpy(s_names[i], t, sizeof t);
            k = -1;
        }
    memcpy(b, &n, 4);
    memcpy(b + 4, s_names, sizeof s_names);
    send_msg_all(MSG_ROOM, b, sizeof b);
}
static void peer_remove(int i) {
    peer_close(&s_peer[i]);
    Peer t = s_peer[i];   /* keeps its buffer */
    for (int k = i; k + 1 < s_npeers; ++k) s_peer[k] = s_peer[k + 1];
    s_peer[s_npeers - 1] = t;
    s_npeers--;
}
/* host, three or more: one is gone, the others play on. Every PC takes its buttons as
 * let go from the same frame, the first the host has none for */
static void peer_gone(int i) {
    const int slot = s_peer[i].slot;
    uint32_t f = s_state == ST_PLAY ? (s_rb ? s_rb_confirmed : s_frame) : 0u;
    if (s_state == ST_PLAY) while (s_have[slot][f % RING] == f + 1u) ++f;
    peer_remove(i);
    s_gone[slot] = f + 1u;
    PadMsg m = { f, PAD_TAG(slot), {0} };
    send_msg_all(MSG_GONE, &m, sizeof m);
    say("player %d left (from frame %u), %d play on", slot + 1, f, s_npeers + 1);
}
static int can_go_on(void) {
    return s_role == ROLE_HOST && s_npeers > 1 && (s_state == ST_PLAY || s_state == ST_SAVE || s_state == ST_SEND || s_state == ST_DRAIN || s_state == ST_RELOAD);
}

static void peer_drop(int i, const char* why) {
    say("a player was not let in: %s", why);
    peer_remove(i);
    room_send();
}

static int s_room_new;
static const char* handle_message(Peer* p, uint32_t type, const uint8_t* body, uint32_t len);
static int main_menu_shown(void);

/* host: take the players who come, until the start */
static void host_wait(void) {
    beacon_tick();
    if (s_npeers < room_for() - 1) {
        SOCKET c = accept(s_listen, NULL, NULL);
        if (c != INVALID_SOCKET) {
            peer_open(&s_peer[s_npeers], c);
            s_npeers++;
            say("a player joined (%d here)", s_npeers + 1);
        }
    } else {
        SOCKET c = accept(s_listen, NULL, NULL);   /* full: no more */
        if (c != INVALID_SOCKET) closesocket(c);
    }
    for (int i = 0; i < s_npeers; ++i) {
        Peer* p = &s_peer[i];
        const int alive = flush(p) && pump(p);
        const char* bad = NULL;
        uint32_t type, len;
        uint8_t* body;
        while (!bad && message(p, &type, &body, &len)) {
            bad = handle_message(p, type, body, len);
            message_done(p, len);
        }
        if (bad || !alive) { peer_drop(i, bad ? bad : "left"); --i; continue; }
    }
    if (s_room_new) { s_room_new = 0; room_send(); }
    int ready = 0;
    for (int i = 0; i < s_npeers; ++i) ready += s_peer[i].ready;
    if (!s_npeers || ready != s_npeers) return;
    /* only from the main menu: both go on from there */
    if (!main_menu_shown()) return;
    if (s_start_wanted || (s_autostart && s_npeers + 1 >= s_autostart)) session_begin();
}

/* join: connect to the host (never blocking the game: the host may be far
 * away or not there at all) */
static void try_connect(void) {
    if (s_role == ROLE_HOST) { host_wait(); return; }
    if (GetTickCount() - s_connect_start > CONNECT_MS) {
        close_all(1, "no host answered at that address");
        return;
    }
    if (s_pending == INVALID_SOCKET) {
        if ((int)(GetTickCount() - s_next_try) < 0) return;   /* not yet */
        s_next_try = GetTickCount() + 1000;
        struct addrinfo hints, *res = NULL;
        char port[16];
        memset(&hints, 0, sizeof hints);
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        snprintf(port, sizeof port, "%d", s_port);
        if (getaddrinfo(s_peer_addr, port, &hints, &res) != 0 || !res) {
            close_all(1, "that address is not valid");
            return;
        }
        s_pending = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        u_long on = 1;
        ioctlsocket(s_pending, FIONBIO, &on);
        connect(s_pending, res->ai_addr, (int)res->ai_addrlen);   /* in progress */
        freeaddrinfo(res);
    }
    fd_set wr, ex;
    FD_ZERO(&wr); FD_ZERO(&ex);
    FD_SET(s_pending, &wr); FD_SET(s_pending, &ex);
    struct timeval now = { 0, 0 };
    if (select(0, NULL, &wr, &ex, &now) <= 0) return;   /* still trying */
    if (FD_ISSET(s_pending, &ex)) {   /* refused: try again in a moment */
        close_sock(&s_pending);
        return;
    }
    Peer* h = &s_peer[0];
    s_npeers = 1;
    peer_open(h, s_pending);
    s_pending = INVALID_SOCKET;
    h->slot = 0;
    h->udp.sin_port = htons((u_short)s_port);   /* the host's game port */
    h->udp_ok = h->ip != 0;
    if (s_udp == INVALID_SOCKET) s_udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_udp != INVALID_SOCKET) { u_long nb = 1; ioctlsocket(s_udp, FIONBIO, &nb); }
    session_reset();
    s_join_loading = 0;
    s_state = ST_LOAD;   /* the host's start: its player numbers, the delay, the state */
    say("connected to %s, waiting for the host to start", s_peer_addr);
}

/* The PlayStation's main RAM but what each PC draws its own way and the game
 * never reads back: the packets and ordering tables (the match's: in the
 * heap, pointed to by the tables below), the health bars' packets in the two
 * characters (the widescreen plugin places them), the drawing environments. */
uint32_t tj_ram_end(void);   /* tomjerry_memory.c: above 2 MB with big-memory, where the heap is then (a match fills under 1 MB of it) */
#define CHECK_TOP 0x80300000u
#define CHECK_END (tj_ram_end() >= CHECK_TOP ? CHECK_TOP : 0x80200000u)
/* The checksum is spread over CHECK_PARTS frames (no hitch on the frame of
 * the check): each PC adds the same part on the same lockstep frame. */
#define CHECK_PARTS 16u
static int s_big_ram;
#define GLYPHS        0x80051CBCu   /* letters drawn this frame (300 at most) */
static struct { uint32_t lo, hi; } s_skip[640];
static int s_nskip;
static void skip(uint32_t lo, uint32_t n) {
    if (lo >= 0x80010000u && lo < 0x80800000u && n && s_nskip < (int)(sizeof s_skip / sizeof s_skip[0])) { s_skip[s_nskip].lo = lo & ~3u; s_skip[s_nskip++].hi = lo + n; }
}
/* test: Tom loses at this frame, on both PCs alike; with more players all but the
 * first, one every 300 frames */
static void test_ko(void) {
    static int at = -1, gap = 300;          /* frame[:frames to the next] */
    if (at < 0) { const char* v = getenv("TJ_ONLINE_KO"); at = v ? atoi(v) : 0; if (v && strchr(v, ':')) gap = atoi(strchr(v, ':') + 1); }
    if (at > 0 && s_frame == (uint32_t)at && in_match()) psx_mod_write_half(0x8006CE50u + 684u, 0);
    for (int i = 2; at > 0 && i < tj_players(); ++i) if (s_frame == (uint32_t)at + (uint32_t)gap * (uint32_t)(i - 1) && in_match()) psx_mod_write_half(tj_actor(i) + 684u, 0);
}
/* test: from this frame, every 300, all stand side by side with brooms in their pockets, on every PC alike */
static void test_arm(void) {
    static int at = -1;
    if (at < 0) { const char* v = getenv("TJ_ONLINE_ARM"); at = v ? atoi(v) : 0; }
    if (at <= 0 || s_frame < (uint32_t)at || (s_frame - (uint32_t)at) % 300u || !in_match()) return;
    for (int i = 0; i < tj_players(); ++i) {
        const uint32_t a = tj_actor(i);
        for (uint32_t k = 0; k < 3u; ++k) { psx_mod_write_half(a + 374u + 2u * k, 9); psx_mod_write_byte(a + 380u + k, 30); }
        psx_mod_write_word(a, (uint32_t)(uint16_t)(45 + 110 * i));
        psx_mod_write_half(a + 4u, psx_mod_read_half(tj_actor(0) + 4u));
        psx_mod_write_half(a + 684u, 900);
    }
}

/* test: this PC alone changes Tom's health at this frame (the games part;
 * the check must see it and the host send its game again) */
static void test_split(void) {
    static int at = -1;
    if (at < 0) { const char* v = getenv("TJ_ONLINE_SPLIT"); at = v ? atoi(v) : 0; }
    if (at > 0 && s_frame == (uint32_t)at && in_match() && !psx_modrb_resimulating()) {
        psx_mod_write_half(0x8006CE50u + 684u, 3);
        at = 0;
    }
}

#define HEAP_PTR      0x800326C8u    /* -> {first block, end, ...} */
/* test: from this frame this PC alone has rubbish in the unused part of every object: nobody may send the game again */
static void test_rubbish(void) {
    static int at = -1;
    if (at < 0) { const char* v = getenv("TJ_ONLINE_RUBBISH"); at = v ? atoi(v) : 0; }
    if (at <= 0 || s_frame < (uint32_t)at || !in_match() || psx_mod_read_word(0x8006B104u) < 60u) return;
    const uint32_t heap = psx_mod_read_word(HEAP_PTR), end = psx_mod_read_word(heap + 4u);
    uint32_t o = psx_mod_read_word(heap);
    for (int guard = 0; guard < 4096 && o >= 0x80010000u && o < end && o < CHECK_END; ++guard) {
        const uint32_t head = psx_mod_read_word(o);
        if (head >> 31 && (head & 0x7FFFFFFCu) == 300u) psx_mod_write_word(o + 4u + 84u, 0x00228790u);
        o += (head & 0x7FFFFFFCu) + 4u;
    }
}

/* test: a power-up's message all the time, on every PC alike */
static void test_say(void) {
    static int every = -1;
    static const char k_say[] = "SPEED UP Now in KITCHEN";
    if (every < 0) { const char* v = getenv("TJ_ONLINE_SAY"); every = v ? atoi(v) : 0; }
    if (every <= 0 || s_frame % (uint32_t)every || !in_match() || psx_mod_read_word(0x8006B104u) < 60u) return;
    for (uint32_t i = 0; i < sizeof k_say; ++i) psx_mod_write_byte(0x80075FB0u + i, (uint8_t)k_say[i]);
    psx_mod_write_word(0x8006A928u, 512u);
    psx_mod_write_word(0x8006A92Cu, 0u);
    psx_mod_write_word(0x8006A930u, 1u);
}

/* in the order of their places, so that going through the memory looks at one at a time */
static int skip_order(const void* a, const void* b) {
    const uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b;
    return x < y ? -1 : x > y;
}
static int s_skip_now;
/* The game's own memory allocator (0x800143C8): blocks one after the other, each with a word
 * before it, in use (bit 31) and how many bytes. What is in the free ones is what was there
 * before: old packets, old pictures, other on every PC. It means nothing, and was taken for a
 * difference: the match stopped and the host's game was sent again, twelve times in an evening. */
static void skip_free_memory(void) {
    const uint32_t heap = psx_mod_read_word(HEAP_PTR);
    if (heap < 0x80010000u || heap >= 0x80800000u) return;
    const uint32_t end = psx_mod_read_word(heap + 4u);
    uint32_t at = psx_mod_read_word(heap);
    for (int guard = 0; guard < 4096 && at >= 0x80010000u && at < end && at < CHECK_END; ++guard) {
        const uint32_t head = psx_mod_read_word(at), bytes = head & 0x7FFFFFFCu;
        if (!(head >> 31)) skip(at + 4u, bytes);
        at += bytes + 4u;
    }
}
/* a block in use, all of it */
static void skip_block(uint32_t at) {
    if (at < 0x80010004u || at >= 0x80800000u) return;
    const uint32_t head = psx_mod_read_word(at - 4u);
    if (head >> 31 && (head & 0x7FFFFFFCu) < 0x10000u) skip(at, head & 0x7FFFFFFCu);
}

static void skip_list(void) {
    s_nskip = 0;
    skip_free_memory();
    skip(0x801FE000u, 0x2000u);                      /* the stack: what past calls left there */
    for (uint32_t i = 0; k_skip[i][0]; ++i) skip(k_skip[i][0], k_skip[i][1]);
    skip(0x8006E3A8u, 0x12F8u);                      /* the closing circle's packets: each on its own view */
    for (int i = 0; i < 32; ++i) {                   /* pictures of the screen: each PC draws its own */
        uint32_t address, bytes;
        if (psx_mod_gpu_readback_range(i, &address, &bytes)) skip(address | 0x80000000u, bytes);
    }
    if (in_match()) {
        skip(0x8006B670u, 0x198u);                   /* the tables: heads, cursors; the views' drawing
                                                        environments (the widescreen plugin adds black rows
                                                        to them, not at 4:3) */
        /* the packet buffers (the game keeps 24-bit addresses) and their
         * cursor: what is drawn, and the HUD icons the widescreen plugin adds
         * there, depend on each PC's view */
        for (uint32_t i = 0; i < 2; ++i) skip(psx_mod_read_word(0x8006B2C0u + 4u * i) | 0x80000000u, tj_packet_bytes((int)i));
        skip(0x8006B808u, 4u);
        skip(0x8006F798u, 2u * 0x3400u);             /* the letters' ready-made packets, one lot for each list */
        skip(0x80075FA0u, 16u);                      /* the flash over a view: a packet that always stays there, tied
                                                        to the list each PC draws, long after the flash */
        skip(0x8006A6B0u, 4u);                       /* how many lines the picture before the end of a round took:
                                                        a time, kept and never read */
        skip(0x8006B2C8u, 0x158u);                   /* the camera the drawing works with, set anew for every
                                                        view: this screen's limits (tomjerry_native.c) */
        for (uint32_t t = 0; t < 6; ++t)
            for (uint32_t k = 0; k < 4; ++k)
                skip(psx_mod_read_word(0x8006B670u + 24u * t + 4u * k) | 0x80000000u, 4u * psx_mod_read_half(0x8006B684u + 24u * t));
        skip(0x8006C8F0u + 292u, 4u);                /* the goal icons' size: the HUD option's */
        skip(0x8006C7C0u + 292u, 4u);
        skip(0x80077210u, 8u);                       /* where the star of a blow is on the screen, in each view */
        for (uint32_t i = 0; i < 2u; ++i) {          /* the health bars' ready-made packets, linked into each PC's list */
            skip_block(psx_mod_read_word(0x8006CA28u + 312u + 4u * i));
            skip_block(psx_mod_read_word(0x8006CE50u + 312u + 4u * i));
        }
        skip(0x8006CA28u + 420u, 96u);
        skip(0x8006CE50u + 420u, 96u);
        skip(0x8006CA28u + 308u, 4u);                /* where a head is on the screen: drawing only */
        skip(0x8006CE50u + 308u, 4u);
        /* the hand as the other view saw it last (+592 + 32 * view): through how many doorways
         * a character is seen depends on this screen's width. The game reads the own view's only. */
        for (int i = 0; i < tj_players(); ++i) skip(tj_actor(i) + 592u + 32u * (uint32_t)((psx_mod_read_byte(tj_actor(i) + 693u) ^ 1u) & 1u), 32u);
    } else {
        skip(0x800641E8u, 4u);                       /* the same of the menu's pictures */
        skip(0x80068260u, 0x960u);                   /* the menu's drawing lists, its letters (2 x 300 x 52 bytes) and */
        skip(0x80068DE8u, 2u * 15600u);              /* their count, made anew for every picture: a line that names a */
        skip(GLYPHS, 4u);                            /* button says L1, LB or L as this PC's pad has it */
    }
    qsort(s_skip, (size_t)s_nskip, sizeof s_skip[0], skip_order);
    int n = 0;                                       /* those that overlap made one */
    for (int i = 0; i < s_nskip; ++i) {
        if (n && s_skip[i].lo <= s_skip[n - 1].hi) { if (s_skip[i].hi > s_skip[n - 1].hi) s_skip[n - 1].hi = s_skip[i].hi; }
        else s_skip[n++] = s_skip[i];
    }
    s_nskip = n;
    s_skip_now = 0;
}
/* the end of the skipped range a is in, or 0 */
static uint32_t skipped(uint32_t a) {
    if (s_skip_now >= s_nskip || (s_skip_now && s_skip[s_skip_now - 1].hi > a)) s_skip_now = 0;     /* from the start again */
    while (s_skip_now < s_nskip && s_skip[s_skip_now].hi <= a) ++s_skip_now;
    return s_skip_now < s_nskip && a >= s_skip[s_skip_now].lo ? (s_skip[s_skip_now].hi + 3u) & ~3u : 0;
}

/* the third's and fourth's own memory (tomjerry_four.c), above what is compared piece
 * by piece: their structs without the packets of their health bars, cameras, pads, places */
static const uint32_t k_more[][2] = { {0x806F2100u, 0x806F2100u + 308u}, {0x806F2100u + 312u, 0x806F2100u + 400u}, {0x806F2100u + 520u, 0x806F2528u + 308u}, {0x806F2528u + 312u, 0x806F2528u + 400u}, {0x806F2528u + 520u, 0x806F2B40u}, {0, 0} };

static void ram_checksum_part(void) {
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    const uint32_t part = ((CHECK_END - 0x80010000u) / CHECK_PARTS + 3u) & ~3u;
    const uint32_t end = s_crc_next + part < CHECK_END ? s_crc_next + part : CHECK_END;
    uint32_t crc = s_crc;
    skip_list();
    if (env_on("TJ_ONLINE_CHK")) {   /* test: what is left out, and the sum so far */
        fprintf(stdout, "CHK p%d f%u at %08X sum %08X:", s_slot + 1, s_crc_frame, s_crc_next, s_crc);
        for (int i = 0; i < s_nskip; ++i) fprintf(stdout, " %X-%X", s_skip[i].lo, s_skip[i].hi);
        fprintf(stdout, "\n");
    }
    for (uint32_t a = s_crc_next; a < end; a += 4) {
        const uint32_t to = skipped(a);
        if (to) { a = to - 4u; continue; }
        uint32_t w = psx_mod_read_word(a);
        for (int k = 0; k < 4; k++) crc = table[(crc ^ (w >> (8 * k))) & 0xFFu] ^ (crc >> 8);
    }
    if (end == CHECK_END && tj_players() > 2)
        for (int i = 0; k_more[i][0]; ++i)
            for (uint32_t a = k_more[i][0]; a < k_more[i][1]; a += 4) {
                const uint32_t to = skipped(a);
                if (to) { a = to - 4u; continue; }
                const uint32_t w = psx_mod_read_word(a);
                for (int k = 0; k < 4; k++) crc = table[(crc ^ (w >> (8 * k))) & 0xFFu] ^ (crc >> 8);
            }
    s_crc = crc;
    s_crc_next = end < CHECK_END ? end : 0u;
}

/* a player's buttons for a frame, as they arrive (more than once: UDP and
 * TCP); the host passes them on to the other players */
static void remote_store(int slot, uint32_t frame, const PSXModPad* pad) {
    static int s_lag = -1;
    if (s_lag < 0) { const char* v = getenv("TJ_ONLINE_LAG"); s_lag = v && v[0] ? atoi(v) : 0; }
    if (slot < 0 || slot >= s_slots || slot == s_slot) return;
    if (s_have[slot][frame % RING] == frame + 1) return;   /* the first copy counts */
    s_pad[slot][frame % RING] = *pad;
    s_have[slot][frame % RING] = frame + 1;
    s_at[slot][frame % RING] = GetTickCount() + (uint32_t)s_lag;
    {   /* test (TJ_ONLINE_JITTER ms): now and then the buttons of 8 frames are held up and arrive together */
        static int jitter = -1;
        if (jitter < 0) { const char* v = getenv("TJ_ONLINE_JITTER"); jitter = v && v[0] ? atoi(v) : 0; }
        if (jitter > 0 && (((frame >> 3) * 2654435761u + (uint32_t)slot * 40503u) >> 16) % 12u == 0u) {
            const int held = jitter - (int)(frame & 7u) * 16;
            if (held > 0) s_at[slot][frame % RING] += (uint32_t)held;
        }
    }
    if (frame + 1 > s_newest[slot]) s_newest[slot] = frame + 1;
    if (s_role == ROLE_HOST && s_slots > 2) {
        PadMsg m = { frame, (uint32_t)slot, *pad };
        for (int i = 0; i < s_npeers; ++i)
            if (s_peer[i].slot != slot) send_msg(&s_peer[i], MSG_PAD, &m, sizeof m);
    }
}

/* this PC's own buttons for a frame (fixed once sent) */
static void local_store(uint32_t frame, const PSXModPad* pad) {
    s_pad[s_slot][frame % RING] = *pad;
    s_have[s_slot][frame % RING] = frame + 1;
    s_at[s_slot][frame % RING] = 0;
    if (frame + 1 > s_newest[s_slot]) s_newest[s_slot] = frame + 1;
}

static void neutral(PSXModPad* p);
static int slot_ready(int slot, uint32_t frame) {
    if (s_gone[slot] && frame + 1u >= s_gone[slot] && s_have[slot][frame % RING] != frame + 1u) {
        neutral(&s_pad[slot][frame % RING]);
        s_pad[slot][frame % RING].connected = 0;         /* told from one who presses nothing */
        s_have[slot][frame % RING] = frame + 1u;
        s_at[slot][frame % RING] = GetTickCount();
        if (frame + 1u > s_newest[slot]) s_newest[slot] = frame + 1u;
    }
    return s_have[slot][frame % RING] == frame + 1 &&
           (slot == s_slot || (int32_t)(GetTickCount() - s_at[slot][frame % RING]) >= 0);
}

/* every other player's buttons for the frame are here */
static int remote_ready(uint32_t frame) {
    for (int s = 0; s < s_slots; ++s)
        if (s != s_slot && !slot_ready(s, frame)) return 0;
    return 1;
}

/* The middle of the game's heap, free all through a match (blocks go at both ends): the rollback's
 * copies leave it out. 64 KB at each side of it are kept, where a match's new blocks go. */
static int free_middle(const uint8_t* ram, uint32_t* lo, uint32_t* hi) {
#define IMG(a) (*(const uint32_t*)(const void*)(ram + ((a) & 0x7FFFFCu)))
    if (!s_big_ram || IMG(MATCH_CODE_AT) != MATCH_CODE || IMG(MENU_CODE_AT) == MENU_CODE || IMG(0x8006B104u) < 60u) return 0;
    const uint32_t heap = IMG(HEAP_PTR);
    if (heap < 0x80010000u || heap >= 0x80800000u) return 0;
    const uint32_t end = IMG(heap + 4u);
    uint32_t at = IMG(heap), best = 0, best_end = 0;
    if (end > 0x80800000u) return 0;
    for (int guard = 0; guard < 4096 && at >= 0x80010000u && at < end; ++guard) {
        const uint32_t head = IMG(at), next = at + 4u + (head & 0x7FFFFFFCu);
        if (next <= at || next > end) return 0;
        if (!(head >> 31) && next - at > best_end - best) { best = at; best_end = next; }
        at = next;
    }
    if (at >= end && best_end - best >= 0x40000u) {
        *lo = ((best & 0x7FFFFFu) + 0x10000u + 63u) & ~63u;
        *hi = ((best_end & 0x7FFFFFu) - 0x10000u) & ~63u;
        return 1;
    }
    return 0;
#undef IMG
}

/* The checked memory of the last two checks, kept so that a mismatch can be
 * written out (online_desync_<role>_<frame>.bin, eight in a session) and the two
 * PCs' files compared: by the time the other PC's checksum arrives the game
 * has moved on. */
#define RB_KEEP_WORDS ((CHECK_TOP - 0x80010000u) / 4u)
static uint32_t* s_rb_keep[2];
static uint32_t s_rb_keep_f[2];
static int s_rb_dumped;
static double s_check_ms;            /* what the last check took */

static void rb_check_compare(Peer* p, uint32_t frame) {
    const uint32_t i = (frame / CHECK_EVERY) % 8u;
    if (s_rbc_mine_f[i] != frame || p->rbc_f[i] != frame || frame > s_rbc_sent) return;
    if (s_rbc_mine[i] != p->rbc[i]) {
        fprintf(stdout, "TOMJERRY ONLINE: DESYNC with player %d at frame %u (mine %08X, theirs %08X)\n", p->slot + 1, frame, s_rbc_mine[i], p->rbc[i]);
        fflush(stdout);
        const int leftovers = s_rbm_mine[i] == p->rbm[i];
        /* one alone may be a moment: while a level loads, a copy may be a byte further than another */
        if (leftovers) p->differs = 0;
        else if (++p->differs >= 2) s_resync_wanted = s_role == ROLE_HOST;
        const uint32_t k = (frame / CHECK_EVERY) & 1u;
        static int told;
        if (leftovers && told < 20) { ++told; say("frame %u: the match is the same, leftovers in the memory are not (nothing to do)", frame); }
        /* (three megabytes to the disk in the middle of a match: of leftovers only for a test) */
        if (s_rb_dumped < (leftovers ? env_on("TJ_ONLINE_KEEP") : 2) && s_rb_keep[k] && s_rb_keep_f[k] == frame) {
            char path[96];
            snprintf(path, sizeof path, "online_desync_p%d_%u.bin", s_slot + 1, frame);
            FILE* df = fopen(path, "wb");
            if (df) { fwrite(s_rb_keep[k], 4, RB_KEEP_WORDS, df); fclose(df); ++s_rb_dumped; }
            say("the games differ at frame %u: memory written to %s", frame, path);
        }
    } else {
        p->differs = 0;
        if ((frame / CHECK_EVERY) % 10 == 0) say("frame %u in step with player %d", frame, p->slot + 1);
    }
    p->rbc_f[i] = 0;
}

static void check_compare(Peer* p) {
    if (!s_check_mine_ok || !p->check_ok || p->check_frame != s_check_frame) return;
    p->check_ok = 0;
    if (s_check_mine == p->check) { p->differs = 0; return; }
    fprintf(stdout, "TOMJERRY ONLINE: DESYNC with player %d at frame %u (mine %08X, theirs %08X)\n",
            p->slot + 1, s_check_frame, s_check_mine, p->check);
    fflush(stdout);
    if (++p->differs >= 2) s_resync_wanted = s_role == ROLE_HOST;
}

/* How hard each PC works, every ten seconds: with it the log of any PC says who slows the
 * match down and with what. Microseconds a picture: all, the work, of it what is played
 * again, the wait for the others' buttons, and pictures whose work was over the time. */
static void load_say(int who, const uint32_t w[5]) {
    say("player %d%s: %.1f pictures a second, %.2f ms of work each (%.2f of it played again), %.2f ms waiting for the others, %u of 600 too long",
        who, who == s_slot + 1 ? " (this PC)" : "", w[0] ? 1e6 / (double)w[0] : 0.0, w[1] / 1000.0, w[2] / 1000.0, w[3] / 1000.0, w[4]);
}

/* one arrived message other than the state; NULL, or why the other PC
 * cannot play with this one */
static const char* handle_message(Peer* p, uint32_t type, const uint8_t* body, uint32_t len) {
    if (type == MSG_PAD && len == sizeof(PadMsg)) {
        PadMsg m;
        memcpy(&m, body, sizeof m);
        if (!tag_ok(m.slot)) return NULL;   /* from before the last start state */
        m.slot &= 0xFFu;
        if (m.frame >= (s_rb ? s_rb_confirmed : s_frame) && m.frame < s_frame + RING - RB_WINDOW - 2 && !env_on("TJ_ONLINE_NOTCPPADS") &&
            (s_role == ROLE_JOIN || (int)m.slot == p->slot))   /* the host takes each player's from that player */
            remote_store((int)m.slot, m.frame, &m.pad);
    } else if (type == MSG_CHECK && (len == 8 || len == 12)) {
        uint32_t f, c;
        memcpy(&f, body, 4); memcpy(&c, body + 4, 4);
        if (s_rb) {
            p->rbc[(f / CHECK_EVERY) % 8u] = c;
            if (len == 12) memcpy(&p->rbm[(f / CHECK_EVERY) % 8u], body + 8, 4);
            else p->rbm[(f / CHECK_EVERY) % 8u] = c;
            p->rbc_f[(f / CHECK_EVERY) % 8u] = f;
            rb_check_compare(p, f);
            return NULL;
        }
        p->check_frame = f; p->check = c; p->check_ok = 1;
        check_compare(p);
    } else if (type == MSG_HELLO && len == 12) {
        uint32_t h[3];
        memcpy(h, body, sizeof h);
        if (h[0] != MAGIC || h[1] != VERSION) return "the other player has a different version of the mod";
        if (h[2] != s_game) return "the other player has another version of the game (all need the same disc and the same 8 MB memory option)";
    } else if (type == MSG_RESYNC && len == 4 && s_role == ROLE_HOST) {
        s_resync_wanted = 1;                          /* a player could not go back: the host's game again */
        s_resync_at = GetTickCount() - 4000u;
    } else if (type == MSG_SETTINGS && len > 0 && len < SETTINGS_CAP) {
        char mine[SETTINGS_CAP], theirs[SETTINGS_CAP];
        game_settings(mine, sizeof mine);
        memcpy(theirs, body, len);
        theirs[len - 1] = 0;
        if (strcmp(mine, theirs) != 0) {
            /* the first entry that differs, for the message */
            const char* a = mine; const char* b = theirs;
            while (*a && *b) {
                const char* ea = strchr(a, ';'); const char* eb = strchr(b, ';');
                if (!ea || !eb) break;
                if ((ea - a) != (eb - b) || strncmp(a, b, (size_t)(ea - a)) != 0) {
                    const char* eq = strchr(a, '=');
                    snprintf(s_mismatch, sizeof s_mismatch, "%.*s", eq && eq < ea ? (int)(eq - a) : 0, a);
                    break;
                }
                a = ea + 1; b = eb + 1;
            }
            if (!s_mismatch[0]) snprintf(s_mismatch, sizeof s_mismatch, "MOD");
            fprintf(stdout, "TOMJERRY ONLINE: settings here %s, there %s\n", mine, theirs);
            return "the PCs have different mod options (they must match to play together)";
        }
        p->ready = 1;
    } else if (type == MSG_NAME && len == NAME_CAP) {
        memcpy(p->name, body, NAME_CAP);
        p->name[NAME_CAP - 1] = 0;
        s_room_new = s_role == ROLE_HOST;
    } else if (type == MSG_ROOM && len == 4u + sizeof s_names && s_role == ROLE_JOIN) {
        memcpy(s_names, body + 4, sizeof s_names);
        for (int i = 0; i < MAX_PLAYERS; ++i) s_names[i][NAME_CAP - 1] = 0;
    } else if (type == MSG_GONE && len == sizeof(PadMsg) && s_role == ROLE_JOIN) {
        PadMsg m;
        memcpy(&m, body, sizeof m);
        const uint32_t slot = m.slot & 0xFFu;
        if (slot && slot < MAX_PLAYERS && (int)slot != s_slot) s_gone[slot] = (tag_ok(m.slot) ? m.frame : 0u) + 1u;
        say("player %u left (from frame %u)", slot + 1u, m.frame);
    } else if (type == MSG_SESSION && len == 16 && s_role == ROLE_JOIN) {
        uint32_t b[4];
        memcpy(b, body, sizeof b);
        s_hide = b[2] & 1u;
        s_keep = b[2] >> 1 & 1u;
        s_cast_same = b[2] >> 2 & 1u;
        s_rb = b[3] != 0;   /* the host's netcode */
        if (b[1] < 2u || b[1] > MAX_PLAYERS || b[0] < 1u || b[0] >= b[1]) return "the host sent a bad start";
        session_players((int)b[1], (int)b[0]);
        say("the host started: %d players, this PC is player %d", s_slots, s_slot + 1);
    } else if (type == MSG_CAST && len == 4) {
        memcpy(&p->cast, body, 4);
    } else if (type == MSG_KEEP && len == 4 && s_role == ROLE_JOIN) {
        s_keep = body[0] != 0;
        say("the host chose: if the games differ, %s", s_keep ? "each goes on with its own" : "at once from the host's");
    } else if (type == MSG_LOAD && len == 20) {
        uint32_t w[5];
        memcpy(w, body, sizeof w);
        load_say(p->slot + 1, w);
    } else if (type == MSG_PING && len == 4) {
        send_msg(p, MSG_PONG, body, 4);
    } else if (type == MSG_PONG && len == 4) {
        uint32_t i;
        memcpy(&i, body, 4);
        if (i < PINGS) {
            DWORD rtt = GetTickCount() - s_ping_sent[i];
            if (rtt > p->rtt_max) p->rtt_max = rtt;
            p->pongs++;
        }
    } else if (type == MSG_DELAY && len == 4) {
        uint32_t d;
        memcpy(&d, body, 4);
        if (d <= MAX_DELAY) s_delay = s_ping_delay = (int)d;
    }
    return NULL;
}

/* everything arrived from one PC, up to the state (join: left for ST_LOAD) */
static int handle_messages(Peer* p) {
    uint32_t type, len;
    uint8_t* body;
    while (message(p, &type, &body, &len)) {
        if (type == MSG_STATE) {   /* left for ST_LOAD */
            if (s_role == ROLE_JOIN && s_state == ST_PLAY) s_state_in = 1;
            return 1;
        }
        const char* bad = handle_message(p, type, body, len);
        if (bad) { close_all(1, bad); return 0; }
        message_done(p, len);
    }
    return 1;
}

static void udp_pump(void);

/* everything arrived from every PC; 0 when the session ended */
static int net_poll(void) {
    {   /* waiting for the other PC is not a stuck program: the runtime's watchdog ends those after 10 s */
        extern void starvation_watchdog_heartbeat(void);
        starvation_watchdog_heartbeat();
    }
    for (int i = 0; i < s_npeers; ++i) {
        Peer* p = &s_peer[i];
        const int alive = flush(p) && pump(p);
        if (!handle_messages(p)) return 0;
        if (!alive && can_go_on()) { peer_gone(i); --i; continue; }
        if (!alive) {
            close_all(1, s_role == ROLE_HOST ? "a player left" : "the host left");
            return 0;
        }
    }
    udp_pump();
    return 1;
}
#endif

#if defined(_WIN32)
/* ---- the online menu ------------------------------------------------------
 * The main menu (ONE PLAYER, TWO PLAYER, CONTINUE, OPTIONS, CREDITS) gets a
 * sixth line, ONLINE; its page takes the place of the list: HOST, JOIN, the
 * opponent's view (shown or hidden), BACK. Everything is drawn by the menu's
 * own text drawer, with the game's letters, and moved with the menu's own
 * buttons: the page only answers the game's questions (what to write on this
 * line, where the selection goes, what Cross does). Once two PCs share the
 * game the line is DISCONNECT, and CONTINUE / ONE PLAYER do nothing. */
#define FN_TEXT       0x8004776Cu   /* (text, x, y, w; h, grey, shining, centred) */
#define RA_TEXT_A     0x8004D9B4u
#define RA_TEXT_B     0x8004DB04u
#define FN_MOVE       0x8004F408u   /* (edge, selection, first, last; ..) -> selection */
#define RA_MOVE       0x8004DB78u
#define FN_ACTION     0x8004F820u   /* (edge, page) -> page */
#define RA_ACTION     0x8004DB38u
#define FN_SOUND      0x8001507Cu   /* (sound, volume) */
#define ITEM_TEXTS    0x8007C6C8u   /* -> the five lines' texts, in the language */
#define DEMO_IN       0x80052E48u   /* frames until the demo */
#define EDGE_P1       0x8003272Cu
#define EDGE_P2       0x80032730u
#define BTN_START     0x0008u
#define BTN_UP        0x0010u
#define BTN_DOWN      0x0040u
#define BTN_TRIANGLE  0x1000u
#define BTN_CROSS     0x4000u
#define MENU_LINES    7
#define LINE_ONLINE   5
#define LINE_MUSIC    6
#define MENU_Y(i)     (94 + 41 * (i))
#define SELECTION 0x80032646u   /* the main menu's line */

#define UI_ROWS 5
#define UI_BACK 4
enum { UI_IDLE, UI_MENU, UI_HOSTING, UI_JOINING, UI_NOTICE };
enum { T_ONLINE, T_HOST, T_JOIN, T_BACK, T_WAITING, T_CANCEL, T_CONNECTING, T_FAILED, T_LOST, T_SEARCH, T_SETTINGS,
       T_STARTING, T_LEAVE, T_SHOWN, T_HIDDEN, T_PORT, T_NAME, T_START, T_PLAYERS, T_WAIT_HOST, T_COUNT };
/* in the order of language_of() */
static const char* const s_texts[7][T_COUNT] = {
    { "ONLINE", "HOST", "JOIN", "BACK", "WAITING", "CANCEL", "CONNECTING", "CONNECTION FAILED",
      "CONNECTION LOST", "CHOOSE A ROOM", "DIFFERENT OPTION", "STARTING", "DISCONNECT", "RIVAL SHOWN", "RIVAL HIDDEN", "PORT",
      "NAME", "START", "PLAYERS", "WAIT FOR THE HOST" },
    { "EN LIGNE", "HEBERGER", "REJOINDRE", "RETOUR", "EN ATTENTE", "ANNULER", "CONNEXION", "CONNEXION ECHOUEE",
      "CONNEXION PERDUE", "CHOISIS UNE PARTIE", "OPTION DIFFERENTE", "DEMARRAGE", "DECONNEXION", "RIVAL VISIBLE", "RIVAL CACHE", "PORT",
      "NOM", "COMMENCER", "JOUEURS", "ATTENDS LE CHEF" },
    { "ONLINE", "HOSTEN", "BEITRETEN", "ZURUECK", "WARTE", "ABBRECHEN", "VERBINDE", "VERBINDUNG GESCHEITERT",
      "VERBINDUNG VERLOREN", "WAEHLE EIN SPIEL", "ANDERE OPTION", "START", "TRENNEN", "GEGNER SICHTBAR", "GEGNER VERBORGEN", "PORT",
      "NAME", "STARTEN", "SPIELER", "WARTE AUF DEN HOST" },
    { "EN LINEA", "CREAR", "UNIRSE", "ATRAS", "ESPERANDO", "CANCELAR", "CONECTANDO", "CONEXION FALLIDA",
      "CONEXION PERDIDA", "ELIGE UNA SALA", "OPCION DISTINTA", "EMPEZANDO", "DESCONECTAR", "RIVAL VISIBLE", "RIVAL OCULTO", "PUERTO",
      "NOMBRE", "EMPEZAR", "JUGADORES", "ESPERA AL ANFITRION" },
    { "ONLINE", "OSPITA", "UNISCITI", "INDIETRO", "IN ATTESA", "ANNULLA", "CONNESSIONE", "CONNESSIONE FALLITA",
      "CONNESSIONE PERSA", "SCEGLI UNA STANZA", "OPZIONE DIVERSA", "SI COMINCIA", "DISCONNETTI", "RIVALE VISIBILE", "RIVALE NASCOSTO", "PORTA",
      "NOME", "INIZIA", "GIOCATORI", "ASPETTA CHI OSPITA" },
    { "ONLINE", "HOSTEN", "DEELNEMEN", "TERUG", "WACHTEN", "ANNULEREN", "VERBINDEN", "VERBINDING MISLUKT",
      "VERBINDING VERBROKEN", "KIES EEN SPEL", "ANDERE OPTIE", "STARTEN", "VERBREKEN", "RIVAAL ZICHTBAAR", "RIVAAL VERBORGEN", "POORT",
      "NAAM", "BEGINNEN", "SPELERS", "WACHT OP DE HOST" },
    { "ONLINE", "VAERT", "DELTAG", "TILBAGE", "VENTER", "ANNULLER", "FORBINDER", "FORBINDELSE FEJLEDE",
      "FORBINDELSE TABT", "VAELG ET RUM", "ANDEN INDSTILLING", "STARTER", "AFBRYD", "RIVAL VIST", "RIVAL SKJULT", "PORT",
      "NAVN", "START", "SPILLERE", "VENT PAA VAERTEN" },
};

static int s_ui = UI_IDLE, s_ui_sel;
/* The music page works with other PCs too: the music is the console's, so all
 * hear the same and all move the page; part of the state sent and put back. */
static struct { int32_t page, sel, track, on, other; } s_mu;   /* track: chosen; on: playing; other: not the menu's */
static uint32_t s_ui_frame;                  /* pad hook calls */
static uint32_t s_menu_seen = 0x80000000u;   /* s_ui_frame when the main menu was last drawn */
static int s_notice_text;
static char s_notice_more[32];
static int s_last_status;
static int s_abort_match;                    /* the other player went: leave the match */
static int s_in_text;                        /* our own call of the drawer */
static volatile int s_window_open;           /* the join window */
static int s_window_italian;

static int main_menu_shown(void) { return s_ui_frame - s_menu_seen < 8u; }

/* the language the menu is written in, by its first line */
static int language_of(void) {
    const uint32_t list = psx_mod_read_word(ITEM_TEXTS);
    if (list < 0x80010000u || list >= 0x80200000u) return 0;
    const uint32_t t = psx_mod_read_word(list);
    if (t < 0x80010000u || t >= 0x80200000u) return 0;
    char c[5];
    for (uint32_t i = 0; i < 5; ++i) c[i] = (char)psx_mod_read_byte(t + i);
    if (!memcmp(c, "UN J", 4)) {   /* UN JOUEUR, UN JUGADOR */
        return c[4] == 'O' ? 1 : 3;
    }
    if (!memcmp(c, "EIN", 3)) return 2;
    if (!memcmp(c, "UN G", 4)) return 4;
    if (!memcmp(c, "EEN", 3)) return 5;
    if (!memcmp(c, "EN ", 3)) return 6;
    return 0;
}
static const char* ui_text(int t) { return s_texts[language_of()][t]; }

static int session_on(void) { return s_state != ST_OFF && s_state != ST_DEAD; }

static void notice(int text) {
    s_ui = UI_NOTICE;
    s_mu.page = 0;
    s_ui_sel = UI_BACK;
    s_notice_text = text;
    s_notice_more[0] = 0;
}

static DWORD WINAPI join_window_thread(LPVOID arg);
static void open_join_window(void) {
    if (s_window_open) return;
    s_window_open = 1;
    s_window_italian = language_of() == 4;
    HANDLE t = CreateThread(NULL, 0, join_window_thread, NULL, 0, NULL);
    if (t) CloseHandle(t); else s_window_open = 0;
}

/* host, somebody is there and checked */
static int ui_can_start(void) {
    if (s_role != ROLE_HOST || s_state != ST_WAIT || !s_npeers) return 0;
    for (int i = 0; i < s_npeers; ++i) if (!s_peer[i].ready) return 0;
    return 1;
}
/* This PC's name, written in the menu's own line: with the keyboard, or with the pad
 * (up and down another letter, right one more, left one less). Enter or Cross: done. */
static int s_naming;
static char s_new_name[NAME_CAP];
#define NAME_LETTERS 12
static int key_held(int k) {
    static int test = -1;                    /* test: a key that Windows says is down, always */
    if (test < 0) { const char* v = getenv("TJ_TEST_STUCK_KEY"); test = v ? (int)strtol(v, NULL, 0) : 0; }
    return (test && k == test) || (GetAsyncKeyState(k) & 0x8000) != 0;
}
/* The keyboard moves the pad too: not while a name is written, nor with its last key. Only
 * the keys pressed for the name count. On a friend's PC Windows says that a key is down all
 * the time: with every key counted, the page never took a button. */
static uint8_t s_name_key[256];
static int key_is_down(void) {
    int any = 0;
    for (int k = 8; k < 0xF0; ++k) if (s_name_key[k]) any |= s_name_key[k] = (uint8_t)key_held(k);
    return any;
}
static void naming_end(void) {
    char t[NAME_CAP];
    s_naming = 0;
    tj_game_letters(t, sizeof t, s_new_name);
    if (t[0]) psx_mod_set_player_name(t);
}
static void naming_keys(void) {              /* once a picture */
    static uint8_t was[256];
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    size_t n = strlen(s_new_name);
    for (int k = 8; k < 0xF0; ++k) {
        const uint8_t down = (uint8_t)key_held(k);
        const int hit = down && !was[k] && pid == GetCurrentProcessId();
        was[k] = down;
        if (!hit || !s_naming) continue;
        s_name_key[k] = 1;
        char c = 0;
        if ((k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9')) c = (char)k;
        else if (k >= VK_NUMPAD0 && k <= VK_NUMPAD9) c = (char)('0' + k - VK_NUMPAD0);
        else if (k == VK_SPACE && n && s_new_name[n - 1] != ' ') c = ' ';
        else if (k == VK_OEM_MINUS || k == VK_SUBTRACT) c = '-';
        else if (k == VK_BACK && n) s_new_name[--n] = 0;
        else if (k == VK_RETURN) { naming_end(); return; }
        if (c && n < NAME_LETTERS) { s_new_name[n++] = c; s_new_name[n] = 0; }
    }
}
static int s_naming_quiet = 8;               /* pictures without a key, after one */
static void naming_pad(uint32_t pad) {
    static const char set[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    if (s_naming_quiet < 8) return;
    size_t n = strlen(s_new_name);
    if (pad & (BTN_UP | BTN_DOWN)) {
        const char* at = n ? strchr(set, s_new_name[n - 1]) : NULL;
        if (!n) ++n;
        s_new_name[n] = 0;
        s_new_name[n - 1] = at && *at ? set[(at - set + (pad & BTN_UP ? 1 : 35)) % 36] : 'A';
    } else if (pad & 0x20u && n < NAME_LETTERS) { s_new_name[n] = 'A'; s_new_name[n + 1] = 0; }
    else if (pad & 0x80u && n) s_new_name[n - 1] = 0;
    else if (pad & (BTN_CROSS | BTN_TRIANGLE)) naming_end();
}

static void music_row(int i, char* out, size_t cap);
/* who is in the room being opened or joined, 0 when only this PC is */
static int ui_names(void) {
    int n = 0;
    if (s_mu.page || (s_ui != UI_HOSTING && s_ui != UI_JOINING)) return 0;
    while (n < MAX_PLAYERS && s_names[n][0]) ++n;
    if (s_ui == UI_HOSTING && n > s_npeers + 1) n = s_npeers + 1;
    return n > 1 ? n : 0;
}
/* one line of the page shown: its text ("" empty), 1 when it can be chosen */
static int ui_row(int i, char* out, size_t cap) {
    out[0] = 0;
    if (s_mu.page) {
        music_row(i, out, cap);
        if (i == 3) snprintf(out, cap, "%s", ui_text(T_BACK));
        return i == 1 || i == 3;
    }
    switch (s_ui) {
    case UI_MENU: {
        const int t[] = { T_HOST, T_JOIN, hide_wanted() ? T_HIDDEN : T_SHOWN, T_NAME, T_BACK };
        if (i == 3) {
            char n[NAME_CAP];
            tj_game_letters(n, sizeof n, s_naming ? s_new_name : own_name());
            snprintf(out, cap, "%s %s%s", ui_text(T_NAME), n, s_naming && s_ui_frame & 16u ? "-" : "");
        } else if (i < UI_ROWS) snprintf(out, cap, "%s", ui_text(t[i]));
        return i < UI_ROWS;
    }
    case UI_HOSTING:
    case UI_JOINING: {
        const int go = s_state == ST_PING || s_state == ST_SAVE || s_state == ST_SEND || s_state == ST_DRAIN || s_state == ST_RELOAD || (s_state == ST_LOAD && s_join_loading);
        int n = 0;
        while (n < MAX_PLAYERS && s_names[n][0]) ++n;
        if (s_ui == UI_HOSTING && n > s_npeers + 1) n = s_npeers + 1;
        if (i == 0 && n > 1 && !go) snprintf(out, cap, "%d %s", n, ui_text(T_PLAYERS));
        else if (i == 0) snprintf(out, cap, "%s", ui_text(go ? T_STARTING : s_ui == UI_HOSTING ? T_WAITING : session_on() ? T_CONNECTING : T_SEARCH));
        if (i == 1 && n < 2 && s_ui == UI_HOSTING && !go) snprintf(out, cap, "%s %d", ui_text(T_PORT), s_port);
        if (i == 3 && ui_can_start()) snprintf(out, cap, "%s", ui_text(T_START));
        else if (i == 3 && n > 1 && !go && s_ui == UI_JOINING) snprintf(out, cap, "%s", ui_text(T_WAIT_HOST));
        if (i == UI_BACK) snprintf(out, cap, "%s", ui_text(T_CANCEL));
        return i == UI_BACK || (i == 3 && ui_can_start());
    }
    case UI_NOTICE:
        if (i == 0) snprintf(out, cap, "%s", ui_text(s_notice_text));
        if (i == 1) snprintf(out, cap, "%s", s_notice_more);
        if (i == UI_BACK) snprintf(out, cap, "%s", ui_text(T_BACK));
        return i == UI_BACK;
    }
    return 0;
}

/* ---- the music page: every track of MUSIC1.XAR, with the game's own player ------ */
#define FN_MUSIC_STOP 0x80016BC0u    /* (0) */
#define FN_MUSIC_PLAY 0x8001870Cu    /* (track, volume, again and again, 0; 1) */
#define MUSIC_VOLUME  0x80032624u    /* the options' */
enum { M_MUSIC, M_MENU, M_HOUSE, M_SPECIAL, M_CREDITS, M_JINGLE, M_STOPPED };
static const char* const s_music_texts[7][M_STOPPED + 1] = {
    { "MUSIC", "MENU", "HOUSE", "SPECIAL LEVEL", "CREDITS", "JINGLE", "STOPPED" },
    { "MUSIQUE", "MENU", "MAISON", "NIVEAU SPECIAL", "CREDITS", "JINGLE", "ARRET" },
    { "MUSIK", "MENU", "HAUS", "SPEZIALLEVEL", "CREDITS", "JINGLE", "GESTOPPT" },
    { "MUSICA", "MENU", "CASA", "NIVEL ESPECIAL", "CREDITOS", "JINGLE", "PARADA" },
    { "MUSICA", "MENU", "CASA", "LIVELLO SPECIALE", "TITOLI", "JINGLE", "FERMA" },
    { "MUZIEK", "MENU", "HUIS", "SPECIAAL LEVEL", "CREDITS", "JINGLE", "GESTOPT" },
    { "MUSIK", "MENU", "HUS", "SPECIEL BANE", "CREDITS", "JINGLE", "STOPPET" },
};
/* the levels play one of the five HOUSE ones, by chance; three have their own */
static const struct { uint8_t track, name, number; } s_tracks[] = {
    { 61, M_MENU, 0 }, { 25, M_HOUSE, 1 }, { 17, M_HOUSE, 2 }, { 33, M_HOUSE, 3 }, { 13, M_HOUSE, 4 }, { 29, M_HOUSE, 5 },
    { 21, M_SPECIAL, 1 }, { 69, M_SPECIAL, 2 }, { 73, M_SPECIAL, 3 }, { 53, M_CREDITS, 0 },
    { 1, M_JINGLE, 1 }, { 9, M_JINGLE, 2 }, { 37, M_JINGLE, 3 }, { 5, M_JINGLE, 4 }, { 41, M_JINGLE, 5 } };
#define TRACKS ((int)(sizeof s_tracks / sizeof *s_tracks))
#define MUSIC_LANGUAGE 0x80032620u
static const char* music_text(int t) {
    const uint32_t l = psx_mod_read_word(MUSIC_LANGUAGE);
    return s_music_texts[l < 7u ? l : 0u][t];
}
void tj_music_name(int i, char* out, size_t cap) {
    if (s_tracks[i].number) snprintf(out, cap, "%s %d", music_text(s_tracks[i].name), s_tracks[i].number);
    else snprintf(out, cap, "%s", music_text(s_tracks[i].name));
}
static void music_row(int i, char* out, size_t cap) {
    if (i == 0) snprintf(out, cap, "%s   %d-%d", music_text(M_MUSIC), s_mu.track + 1, TRACKS);
    if (i == 1) tj_music_name(s_mu.track, out, cap);
    if (i == 2 && !s_mu.on) snprintf(out, cap, "%s", music_text(M_STOPPED));
}

/* the text drawer's arguments for a line of ours */
static int s_text_high;                 /* the main menu's own lines: narrower than high; 0: as wide */
static void text_args(struct CPUState* cpu, uint32_t sp, uint32_t text, int x, int y, int size, int grey, int shining) {
    cpu->gpr[4] = text;
    cpu->gpr[5] = (uint32_t)x;
    cpu->gpr[6] = (uint32_t)y;
    cpu->gpr[7] = (uint32_t)size;
    psx_mod_write_word(sp + 16u, (uint32_t)(s_text_high ? s_text_high : size));
    psx_mod_write_word(sp + 20u, (uint32_t)grey);
    psx_mod_write_word(sp + 24u, (uint32_t)shining);
    psx_mod_write_word(sp + 28u, 1u);
}
static void guest_string(uint32_t at, const char* s) {
    uint32_t i = 0;
    for (; s[i] && i < 47u; ++i) psx_mod_write_byte(at + i, (uint8_t)s[i]);
    psx_mod_write_byte(at + i, 0);
}
#define TEXT_X  250
#define LINE_Y(i) (112 + 46 * (i))
/* What is written left of the panel's repainted part (it follows Tom's body) stays
 * there on every page after: long lines in narrower letters. */
#define TEXT_WIDE 322
static int s_text_size = 35;            /* the biggest; the main menu's own lines are smaller */
static int text_size(const char* s) {
    const int n = (int)strlen(s);
    return n * s_text_size > TEXT_WIDE ? TEXT_WIDE / n : s_text_size;
}

extern int g_psx_call_bail;
/* a game function called from a hook, from a stack frame of our own; 0: the
 * guest went elsewhere */
static int guest_call(struct CPUState* cpu, uint32_t fn, const char* text, int y, int shining, int a0, int a1) {
    uint32_t gpr[32];
    const uint32_t hi = cpu->hi, lo = cpu->lo, pc = cpu->pc;
    memcpy(gpr, cpu->gpr, sizeof gpr);
    const uint32_t sp = gpr[29] - 128u;
    cpu->gpr[29] = sp;
    if (text) {
        guest_string(sp + 64u, text);
        text_args(cpu, sp, sp + 64u, TEXT_X, y, text_size(text), 0, shining);
    } else {
        cpu->gpr[4] = (uint32_t)a0;
        cpu->gpr[5] = (uint32_t)a1;
    }
    cpu->pc = 0;
    tj_busy(&s_in_text, 1, 0);
    psx_dispatch_call(cpu, fn, gpr[31]);
    s_in_text = 0;
    if (g_psx_call_bail || cpu->pc != 0) return 0;
    memcpy(cpu->gpr, gpr, sizeof gpr);
    cpu->hi = hi; cpu->lo = lo; cpu->pc = pc;
    return 1;
}

/* the main menu's five lines, one call each: ours in their place */
static int text_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (s_in_text) return 0;
    const uint32_t ra = cpu->gpr[31] | 0x80000000u;
    if (ra != RA_TEXT_A && ra != RA_TEXT_B) return 0;
    const int i = (int)cpu->gpr[19];
    const uint32_t sp = cpu->gpr[29];
    const int sel = (int16_t)psx_mod_read_half(SELECTION);
    s_menu_seen = s_ui_frame;
    if (s_mu.page || (s_ui != UI_IDLE && s_state != ST_PLAY)) {
        char t[48] = "";
        if (i == 0) (void)ui_row(5, t, sizeof t);
        if (t[0] && !guest_call(cpu, FN_TEXT, t, LINE_Y(5), 0, 0, 0)) return 0;
        /* the players' names one under the other, all as big, between the first line and START */
        for (int k = 0, n = i == 0 ? ui_names() : 0; k < n; ++k) {
            char name[NAME_CAP];
            tj_game_letters(name, sizeof name, s_names[k]);
            if (!name[0]) continue;
            s_text_size = 21; s_text_high = 22;
            const int ok = guest_call(cpu, FN_TEXT, name, 206 - 31 * n / 2 + 31 * k, 0, 0, 0);
            s_text_size = 35; s_text_high = 0;
            if (!ok) return 0;
        }
        const int can = ui_row(i, t, sizeof t);
        if (!t[0]) return 1;   /* nothing on this line */
        guest_string(cpu->gpr[4], t);
        static const int k_y[UI_ROWS] = { 96, 158, 204, 284, 330 };      /* round the names */
        text_args(cpu, sp, cpu->gpr[4], TEXT_X, ui_names() ? k_y[i] : LINE_Y(i) + 22, text_size(t), 0, can && i == (s_mu.page ? s_mu.sel : s_ui_sel));
        return 0;
    }
    if (i == 0) {
        s_text_size = (int)cpu->gpr[7];
        s_text_high = (int)psx_mod_read_word(sp + 16u);
        const int ok = guest_call(cpu, FN_TEXT, ui_text(s_state == ST_PLAY ? T_LEAVE : T_ONLINE), MENU_Y(LINE_ONLINE), sel == LINE_ONLINE, 0, 0) &&
                       guest_call(cpu, FN_TEXT, music_text(M_MUSIC), MENU_Y(LINE_MUSIC), sel == LINE_MUSIC, 0, 0);
        s_text_size = 35;
        s_text_high = 0;
        if (!ok) return 0;
    }
    cpu->gpr[6] = (uint32_t)MENU_Y(i);
    if (i == 1 && tj_big_memory()) {     /* TWO PLAYER: up to four play now */
        static const char* const k[] = {"MULTIPLAYER", "MULTIJOUEUR", "MEHRSPIELER", "MULTIJUGADOR", "MULTIGIOCATORE", "MULTIPLAYER", "MULTIPLAYER"};
        const uint32_t l = psx_mod_read_word(0x80032620u);
        const char* const t = k[l < 7u ? l : 0u];
        const int n = (int)strlen(t);
        guest_string(cpu->gpr[4], t);
        if (n * (int)cpu->gpr[7] > TEXT_WIDE) cpu->gpr[7] = (uint32_t)(TEXT_WIDE / n);
    }
    if (s_state == ST_PLAY && (i == 0 || i == 2)) {   /* not with two PCs */
        psx_mod_write_word(sp + 20u, 1u);
        psx_mod_write_word(sp + 24u, 0u);
    }
    return 0;
}

/* where the selection goes */
static int move_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != RA_MOVE) return 0;
    if (s_mu.page || (s_ui != UI_IDLE && s_state != ST_PLAY)) { cpu->gpr[2] = cpu->gpr[5]; return 1; }
    cpu->gpr[7] = LINE_MUSIC;
    if (s_state == ST_PLAY) psx_mod_write_word(EDGE_P1, psx_mod_read_word(EDGE_P1) | psx_mod_read_word(EDGE_P2));
    return 0;
}

static void sound(struct CPUState* cpu, int id) { (void)guest_call(cpu, FN_SOUND, NULL, 0, 0, id, 15); }

static void music_play(struct CPUState* cpu, int track, int again) {
    uint32_t gpr[32];
    const uint32_t hi = cpu->hi, lo = cpu->lo, pc = cpu->pc, stop = track < 0;
    for (int step = 0; step < (stop ? 1 : 2); ++step) {
        memcpy(gpr, cpu->gpr, sizeof gpr);
        cpu->gpr[29] = gpr[29] - 64u;
        cpu->gpr[4] = step ? (uint32_t)track : 0u;
        cpu->gpr[5] = psx_mod_read_word(MUSIC_VOLUME) * 1638u & 0xFFFEu;
        cpu->gpr[6] = (uint32_t)again;
        cpu->gpr[7] = 0;
        psx_mod_write_word(cpu->gpr[29] + 16u, 1u);
        cpu->pc = 0;
        psx_dispatch_call(cpu, step ? FN_MUSIC_PLAY : FN_MUSIC_STOP, gpr[31]);
        if (g_psx_call_bail || cpu->pc != 0) return;
        memcpy(cpu->gpr, gpr, sizeof gpr);
        cpu->hi = hi; cpu->lo = lo; cpu->pc = pc;
    }
}
static void music_track(struct CPUState* cpu) {
    s_mu.on = 1;
    s_mu.other = s_mu.track != 0;
    music_play(cpu, s_tracks[s_mu.track].track, s_tracks[s_mu.track].name != M_JINGLE);
}
/* The track that plays, from where on the disc the player started it (as
 * FN_MUSIC_PLAY works it out); -1: none of ours. For the pause menu, that has
 * the ones that play on and on: tj_music_count of them. */
#define MUSIC_FILES   0x800334F8u
int tj_music_count(void) { int n = 0; while (n < TRACKS && s_tracks[n].name != M_JINGLE) ++n; return n; }
int tj_music_now(struct CPUState* cpu) {
    const uint32_t stream = psx_mod_read_word(cpu->gpr[28] + 408u);
    const uint32_t obj = stream >= 0x80010000u && stream < 0x80800000u ? psx_mod_read_word(stream + 16u) : 0u;
    if (obj < 0x80010000u || obj >= 0x80800000u) return -1;
    for (int i = 0; i < tj_music_count(); ++i) {
        const uint32_t t = s_tracks[i].track, f = psx_mod_read_word(MUSIC_FILES + 4u * (t & 3u));
        if (f < 0x80010000u || f >= 0x80800000u) return -1;
        const uint32_t shift = psx_mod_read_half(f + 6u), part = t >> 2 & psx_mod_read_half(f + 8u);
        const uint32_t at = f + psx_mod_read_half(f + 10u + 2u * part) + 2u * (t >> (shift + 2u));
        const uint32_t sector = psx_mod_read_word(f) + ((uint32_t)psx_mod_read_half(at) << shift) + part + 150u;
        const uint32_t v[3] = { sector / 4500u, sector / 75u % 60u, sector % 75u };
        int same = 1;
        for (uint32_t k = 0; k < 3u; ++k) if (psx_mod_read_byte(obj + 20u + k) != (v[k] / 10u << 4 | v[k] % 10u)) same = 0;
        if (same) return i;
    }
    return -1;
}
/* The book of the levels is silent, as on the console; but going back from it to the pages
 * before, the music must return. Nothing plays and the player is free: the menu's track. */
void tj_music_keep(struct CPUState* cpu) {
    if (psx_mod_read_word(cpu->gpr[28] + 408u) || psx_mod_read_word(cpu->gpr[28] + 452u)) return;
    music_play(cpu, s_tracks[0].track, 1);
}
void tj_music_set(struct CPUState* cpu, int i) { music_play(cpu, s_tracks[i].track, 1); }

static void ui_close(void) {
    s_ui = UI_IDLE;
    if (session_on()) tj_online_cancel();
}

static struct { uint32_t seen; } s_menu;       /* the same on every PC */
/* what Cross and Triangle do on the menu; returns 1 when the game does nothing */
static int action_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t now = psx_mod_read_word(0x800332CCu);
    if (now - s_menu.seen > 8u) tj_music_keep(cpu);          /* any page of the menus, back from the book */
    s_menu.seen = now;
    if ((cpu->gpr[31] | 0x80000000u) != RA_ACTION) return 0;
    const int sel = (int16_t)psx_mod_read_half(SELECTION);
    uint32_t pad = cpu->gpr[4] & 0xFFFFu;
    if (s_state == ST_PLAY) pad = (psx_mod_read_word(EDGE_P1) | psx_mod_read_word(EDGE_P2)) & 0xFFFFu;
    if (s_mu.page) {                     /* left and right: another track; Cross on it: stop, play */
        psx_mod_write_word(DEMO_IN, 1800u);
        if (pad & (BTN_UP | BTN_DOWN)) {
            s_mu.sel = 4 - s_mu.sel;
            sound(cpu, 2);
        } else if (pad & (0x20u | 0x80u)) {
            s_mu.sel = 1;
            s_mu.track = (s_mu.track + (pad & 0x80u ? TRACKS - 1 : 1)) % TRACKS;
            music_track(cpu);
        } else if (pad & BTN_CROSS && s_mu.sel == 1) {
            if (s_mu.on) { s_mu.on = 0; s_mu.other = 1; music_play(cpu, -1, 0); }
            else music_track(cpu);
        } else if (pad & (BTN_TRIANGLE | BTN_CROSS)) {
            sound(cpu, 4);
            if (s_mu.other) music_play(cpu, s_tracks[0].track, 1);
            s_mu.page = 0;
        }
        cpu->gpr[2] = 0;
        return 1;
    }
    if (sel == LINE_MUSIC && (s_ui == UI_IDLE || s_state == ST_PLAY) && (pad & (BTN_CROSS | BTN_TRIANGLE)) == BTN_CROSS) {
        s_mu.page = s_mu.sel = s_mu.on = 1;
        s_mu.track = s_mu.other = 0;
        sound(cpu, 5);
        psx_mod_write_word(DEMO_IN, 1800u);
        cpu->gpr[2] = 0;
        return 1;
    }
    if (s_state == ST_PLAY) {
        const uint32_t p1 = psx_mod_read_word(EDGE_P1), p2 = psx_mod_read_word(EDGE_P2);
        psx_mod_write_word(DEMO_IN, 1800u);
        cpu->gpr[4] = (p1 | p2) & (BTN_CROSS | BTN_TRIANGLE);
        if (cpu->gpr[4] != BTN_CROSS) return 0;
        int own = 0;                         /* which PC pressed it */
        for (uint32_t k = 1; k < 10u && k <= s_frame; ++k)
            own |= s_have[s_slot][(s_frame - k) % RING] == s_frame - k + 1u && !(s_pad[s_slot][(s_frame - k) % RING].buttons & BTN_CROSS);
        if (sel == 5 && own && !psx_modrb_resimulating()) tj_online_cancel();
        if (sel == 0 || sel == 2 || sel >= 5) { cpu->gpr[2] = 0; return 1; }
        return 0;
    }
    if (s_ui == UI_IDLE) {
        if (sel != 5 || pad != BTN_CROSS) return 0;
        s_ui = UI_MENU;
        s_ui_sel = 0;
        sound(cpu, 5);
        psx_mod_write_word(DEMO_IN, 1800u);
        cpu->gpr[2] = 0;
        return 1;
    }
    if (s_naming || s_naming_quiet < 8) {
        if (s_naming) naming_pad(pad);
        cpu->gpr[2] = 0;
        return 1;
    }
    if (s_ui == UI_HOSTING && (pad & (BTN_UP | BTN_DOWN)) && ui_can_start()) {
        s_ui_sel = 7 - s_ui_sel;
        sound(cpu, 2);
    } else if (s_ui == UI_MENU && (pad & (BTN_UP | BTN_DOWN))) {
        s_ui_sel = (s_ui_sel + (pad & BTN_UP ? UI_ROWS - 1 : 1)) % UI_ROWS;
        sound(cpu, 2);
    } else if (pad & BTN_TRIANGLE) {
        if (s_ui == UI_MENU) s_ui = UI_IDLE;
        else { ui_close(); s_ui = UI_MENU; s_ui_sel = 0; }
        sound(cpu, 4);
    } else if (pad & BTN_CROSS) {
        sound(cpu, 5);
        if (s_ui == UI_MENU) {
            if (s_ui_sel == 0) { s_ui = UI_HOSTING; s_ui_sel = UI_BACK; s_autostart = 0; tj_online_host(0); }
            else if (s_ui_sel == 1) { s_ui = UI_JOINING; s_ui_sel = UI_BACK; open_join_window(); }
            else if (s_ui_sel == 2) s_hide_choice = !hide_wanted();
            else if (s_ui_sel == 3) {
                s_naming = 1;
                tj_game_letters(s_new_name, sizeof s_new_name, own_name());
                s_new_name[NAME_LETTERS] = 0;
            } else s_ui = UI_IDLE;
        } else if (s_ui == UI_HOSTING && s_ui_sel == 3 && ui_can_start()) s_start_wanted = 1;
        else {
            ui_close();
            s_ui = UI_MENU;
            s_ui_sel = 0;
        }
    }
    cpu->gpr[2] = 0;
    return 1;
}

/* once a frame: what the session's changes mean for the menu and the match */
static void ui_tick(void) {
    static int s_window_was, could;
    s_ui_frame++;
    if (s_ui == UI_MENU) naming_keys();
    if (s_naming && s_ui != UI_MENU) s_naming = 0;
    static int since;                        /* the name was written: a second at most, whatever the keys do */
    since = s_naming ? 0 : since + (since < 60);
    s_naming_quiet = since >= 60 || !(s_naming || s_naming_quiet < 8) ? 8 : key_is_down() ? 0 : s_naming_quiet + (s_naming_quiet < 8);
    if (s_ui == UI_HOSTING && ui_can_start() != could) s_ui_sel = (could = !could) ? 3 : UI_BACK;
    const int st = tj_online_status();
    if (st != s_last_status) {
        if (st == TJ_ONLINE_WAITING) s_ui = UI_HOSTING, s_ui_sel = UI_BACK;
        if (st == TJ_ONLINE_CONNECTING) s_ui = UI_JOINING, s_ui_sel = UI_BACK;
        if (st == TJ_ONLINE_PLAYING) s_ui = UI_IDLE;
        if (st == TJ_ONLINE_FAILED) {
            notice(s_mismatch[0] ? T_SETTINGS : s_last_status == TJ_ONLINE_PLAYING ? T_LOST : T_FAILED);
            snprintf(s_notice_more, sizeof s_notice_more, "%s", s_mismatch);
            s_mismatch[0] = 0;
        }
        if (s_last_status == TJ_ONLINE_PLAYING) s_abort_match = 1;
        s_last_status = st;
    }
    /* the join window closed without a choice */
    if (s_window_was && !s_window_open && s_ui == UI_JOINING && !session_on() && !s_req) { s_ui = UI_MENU; s_ui_sel = 1; }
    s_window_was = s_window_open;
    if (s_view_left && (session_on() || !in_match())) {
        s_view_left = 0;
        if (!session_on()) { s_view = -1; view_session(0); }
    }
    if (s_abort_match && !session_on()) {
        if (main_menu_shown()) { s_abort_match = 0; if (s_order.n) g_tj_four.n = 2; s_order.n = 0; }
        else if (in_match()) psx_mod_write_word(0x800653B4u, 1u);   /* leave the match, as the pause menu's QUIT does */
    }
}
#endif

#if defined(_WIN32)
/* ---- the join window ------------------------------------------------------ */
enum { ID_LIST = 101, ID_ADDR, ID_PORT, ID_JOIN, ID_CANCEL, ID_TIMER };
static HWND s_list, s_addr_edit, s_port_edit;
static TjOnlineRoom s_shown[16];
static int s_shown_n = -1;

static void list_refresh(void) {
    TjOnlineRoom rooms[16];
    memset(rooms, 0, sizeof rooms);
    const int n = tj_online_search_poll(rooms, 16);
    if (n == s_shown_n && !memcmp(rooms, s_shown, sizeof(TjOnlineRoom) * (size_t)n)) return;
    const int sel = (int)SendMessageA(s_list, LB_GETCURSEL, 0, 0);
    SendMessageA(s_list, LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < n; i++) {
        char line[128];
        snprintf(line, sizeof line, "%s   (%s:%d)", rooms[i].name, rooms[i].addr, rooms[i].port);
        SendMessageA(s_list, LB_ADDSTRING, 0, (LPARAM)line);
    }
    if (sel >= 0 && sel < n) SendMessageA(s_list, LB_SETCURSEL, (WPARAM)sel, 0);
    memcpy(s_shown, rooms, sizeof rooms);
    s_shown_n = n;
}

static LRESULT CALLBACK join_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER:
        list_refresh();
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wp);
        if (id == ID_LIST && HIWORD(wp) == LBN_SELCHANGE) {
            const int i = (int)SendMessageA(s_list, LB_GETCURSEL, 0, 0);
            if (i >= 0 && i < s_shown_n) {
                char port[16];
                snprintf(port, sizeof port, "%d", s_shown[i].port);
                SetWindowTextA(s_addr_edit, s_shown[i].addr);
                SetWindowTextA(s_port_edit, port);
            }
            return 0;
        }
        if (id == ID_JOIN || id == IDOK || (id == ID_LIST && HIWORD(wp) == LBN_DBLCLK)) {
            if (id == ID_LIST) SendMessageA(w, WM_COMMAND, MAKEWPARAM(ID_LIST, LBN_SELCHANGE), 0);
            char addr[64], port[16];
            GetWindowTextA(s_addr_edit, addr, sizeof addr);
            GetWindowTextA(s_port_edit, port, sizeof port);
            char* a = addr;
            while (*a == ' ') a++;
            if (!*a) { SetFocus(s_addr_edit); return 0; }
            tj_online_join(a, atoi(port) > 0 ? atoi(port) : TJ_ONLINE_PORT);
            DestroyWindow(w);
            return 0;
        }
        if (id == ID_CANCEL || id == IDCANCEL) { DestroyWindow(w); return 0; }
        break;
    }
    case WM_CLOSE:
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        KillTimer(w, ID_TIMER);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(w, msg, wp, lp);
}

static DWORD WINAPI join_window_thread(LPVOID arg) {
    (void)arg;
    const int it = s_window_italian;
    const char* title = it ? "Tom and Jerry - Unisciti a una partita online" : "Tom and Jerry - Join an online game";
    WNDCLASSA wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = join_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "TjOnlineJoin";
    RegisterClassA(&wc);   /* fails harmlessly the second time */
    RECT r = { 0, 0, 460, 330 };
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRect(&r, style, FALSE);
    const int ww = r.right - r.left, wh = r.bottom - r.top;
    HWND w = CreateWindowExA(WS_EX_TOPMOST, "TjOnlineJoin", title, style,
                             (GetSystemMetrics(SM_CXSCREEN) - ww) / 2, (GetSystemMetrics(SM_CYSCREEN) - wh) / 2,
                             ww, wh, NULL, NULL, wc.hInstance, NULL);
    if (!w) { s_window_open = 0; return 0; }
    HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HWND c;
#define CTL(cls, text, st, x, y, cw, ch, id) \
    (c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | (st), x, y, cw, ch, w, (HMENU)(INT_PTR)(id), wc.hInstance, NULL), \
     SendMessageA(c, WM_SETFONT, (WPARAM)font, TRUE), c)
    CTL("STATIC", it ? "Stanze trovate sulle reti di questo PC (LAN, Radmin, Hamachi...):"
                     : "Rooms found on this PC's networks (LAN, Radmin, Hamachi...):", 0, 12, 10, 436, 18, 0);
    s_list = CTL("LISTBOX", "", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | WS_TABSTOP, 12, 30, 436, 150, ID_LIST);
    CTL("STATIC", it ? "Oppure scrivi l'indirizzo IP dell'host e la porta:"
                     : "Or type the host's IP address and port:", 0, 12, 192, 436, 18, 0);
    CTL("STATIC", it ? "Indirizzo IP:" : "IP address:", 0, 12, 216, 90, 18, 0);
    s_addr_edit = CTL("EDIT", "", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, 104, 213, 200, 22, ID_ADDR);
    CTL("STATIC", it ? "Porta:" : "Port:", 0, 316, 216, 40, 18, 0);
    char port[16];
    snprintf(port, sizeof port, "%d", TJ_ONLINE_PORT);
    s_port_edit = CTL("EDIT", port, WS_BORDER | ES_NUMBER | WS_TABSTOP, 358, 213, 90, 22, ID_PORT);
    CTL("STATIC", it ? "Chi fa da host deve aprire questa porta (TCP e UDP) sul router; con Radmin non serve."
                     : "The host must open this port (TCP and UDP) on the router; not needed with Radmin.", 0, 12, 244, 436, 30, 0);
    CTL("BUTTON", it ? "Entra" : "Join", BS_DEFPUSHBUTTON | WS_TABSTOP, 238, 284, 100, 30, ID_JOIN);
    CTL("BUTTON", it ? "Annulla" : "Cancel", BS_PUSHBUTTON | WS_TABSTOP, 348, 284, 100, 30, ID_CANCEL);
#undef CTL
    s_shown_n = -1;
    tj_online_search_start();
    list_refresh();
    SetTimer(w, ID_TIMER, 500, NULL);
    ShowWindow(w, SW_SHOW);
    SetForegroundWindow(w);
    SetFocus(s_list);
    MSG m;
    while (GetMessageA(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageA(w, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    tj_online_search_stop();
    s_window_open = 0;
    return 0;
}
#endif

#if defined(_WIN32)
/* How early each player's buttons come: so many frames of them are here from the present one on
 * (1: just in time, 0: this frame is guessed, below: older ones too), smoothed. Every PC tells
 * the others, 5 bits a player in quarters of a frame from -4, the host the worst of all it
 * knows; so each player learns how late its own buttons may leave. A PC that is quick at
 * playing again can do with less, and says so in the number itself. */
static float s_early[MAX_PLAYERS];
static float s_work_mine;            /* ms a picture, of the last load_tick; 0: not known yet */
#define EARLY_FREE 0x7FFFu           /* the most, for three players */
static int early_place(int of, int slot) { return slot < of ? slot : slot - 1; }      /* the sender's own is left out */
static uint32_t early_pack(const Peer* to) {
    const float easy = s_work_mine > 0.0f && s_work_mine < 7.0f ? 0.8f : 0.0f;
    uint32_t w = 0;
    for (int s = 0; s < MAX_PLAYERS; ++s) {
        if (s == s_slot) continue;
        int q = 31;
        if (s < s_slots) {
            q = (int)((s_early[s] + easy + 4.0f) * 4.0f);
            if (q < 0) q = 0; else if (q > 31) q = 31;
            for (int i = 0; i < s_npeers; ++i) {
                const Peer* p = &s_peer[i];
                if (p == to || p->slot == s) continue;
                const int there = (int)(p->early >> (5 * early_place(p->slot, s)) & 31u);
                if (there < q) q = there;
            }
        }
        w |= (uint32_t)q << (5 * early_place(s_slot, s));
    }
    return w;
}
/* the least early this PC's own buttons are anywhere */
static float early_own(void) {
    int q = 31;
    for (int i = 0; i < s_npeers; ++i) {
        const int there = (int)(s_peer[i].early >> (5 * early_place(s_peer[i].slot, s_slot)) & 31u);
        if (there < q) q = there;
    }
    return (float)q * 0.25f - 4.0f;
}
/* one player's last UDP_FRAMES frames of buttons, to one PC */
static void udp_send_slot(Peer* to, int slot) {
    const uint32_t newest1 = slot == s_slot ? s_last_sent + 1u : s_newest[slot];
    if (!newest1) return;
    UdpPads u;
    memset(&u, 0, sizeof u);
    u.magic = UDP_MAGIC;
    u.slot = PAD_TAG(slot);
    u.newest = newest1 - 1u;
    u.sent_ms = GetTickCount();
    u.echo_ms = to->peer_ms;
    u.hold_ms = to->peer_ms ? GetTickCount() - to->peer_ms_at : 0;
    /* rollback play: how far this PC runs past the confirmed frames (x16),
     * so the one further ahead can let the others catch up */
    u.ask_lead = s_rb ? (0x80000000u | early_pack(to) << 16 | (uint16_t)(int16_t)(s_rb_ahead_avg * 16.0f)) : (uint32_t)s_loss_bonus;
    for (int i = 0; i < UDP_FRAMES; ++i) {
        const uint32_t fr = u.newest - (uint32_t)(UDP_FRAMES - 1 - i);
        if ((int32_t)fr < 0 || s_have[slot][fr % RING] != fr + 1) continue;
        u.pad[i] = s_pad[slot][fr % RING];
        u.have |= 1u << i;
    }
    sendto(s_udp, (const char*)&u, sizeof u, 0, (const struct sockaddr*)&to->udp, sizeof to->udp);
}

/* this PC's buttons to the host; the host: every player's to every other */
static void udp_send(void) {
    if (s_udp == INVALID_SOCKET) return;
    for (int i = 0; i < s_npeers; ++i) {
        Peer* p = &s_peer[i];
        if (!p->udp_ok) continue;
        if (s_role == ROLE_JOIN) { udp_send_slot(p, s_slot); continue; }
        for (int s = 0; s < s_slots; ++s)
            if (s != p->slot) udp_send_slot(p, s);
    }
}

static void udp_pump(void) {
    if (s_udp == INVALID_SOCKET) return;
    for (;;) {
        UdpPads u;
        struct sockaddr_in from;
        int fl = sizeof from;
        const int n = recvfrom(s_udp, (char*)&u, sizeof u, 0, (struct sockaddr*)&from, &fl);
        if (n == SOCKET_ERROR) return;
        if (n != (int)sizeof u || u.magic != UDP_MAGIC || !tag_ok(u.slot)) continue;
        u.slot &= 0xFFu;
        {   /* test: a bad network (TJ_ONLINE_UDPDROP = percent of packets lost) */
            static int s_drop = -1;
            if (s_drop < 0) { const char* v = getenv("TJ_ONLINE_UDPDROP"); s_drop = v && v[0] ? atoi(v) : 0; }
            if (s_drop > 0 && rand() % 100 < s_drop) continue;
        }
        Peer* p;
        if (s_role == ROLE_HOST) {
            /* each player sends its own buttons; the first packet names its
             * address (through its router), which must be its TCP one */
            p = peer_of_slot((int)u.slot);
            if (!p || from.sin_addr.s_addr != p->ip) continue;
            p->udp = from;
            p->udp_ok = 1;
        } else {
            if (!s_npeers) continue;
            p = &s_peer[0];
            if (from.sin_addr.s_addr != p->ip) continue;
        }
        s_stat_udp++;
        if (u.ask_lead & 0x80000000u) { p->ahead = (float)(int16_t)(u.ask_lead & 0xFFFFu) / 16.0f; p->early = u.ask_lead >> 16 & EARLY_FREE; }
        else if (u.ask_lead <= 8u) p->bonus = (int)u.ask_lead;
        if (u.echo_ms) {   /* a round trip: now - our time - the time it waited there */
            const uint32_t rtt = GetTickCount() - u.echo_ms - u.hold_ms;
            if (rtt < 5000u && (float)rtt > s_rtt_est) s_rtt_est = (float)rtt;
        }
        if (u.sent_ms - p->peer_ms < 0x80000000u || !p->peer_ms) { p->peer_ms = u.sent_ms; p->peer_ms_at = GetTickCount(); }
        for (int i = 0; i < UDP_FRAMES; ++i) {
            if (!(u.have & (1u << i))) continue;
            const uint32_t fr = u.newest - (uint32_t)(UDP_FRAMES - 1 - i);
            if ((int32_t)fr < 0 || fr < (s_rb ? s_rb_confirmed : s_frame) || fr >= s_frame + RING - RB_WINDOW - 2) continue;
            remote_store((int)u.slot, fr, &u.pad[i]);
        }
    }
}

/* how many frames ahead this PC sends its buttons: half a round trip, plus
 * margin; up at once when the network gets slower, down slowly */
static void adapt_delay(void) {
    if (s_delay_fixed) { s_send_delay = s_delay; return; }
    s_rtt_est *= 0.995f;   /* the worst recent round trip, fading in ~10 s */
    if (s_loss_bonus > 0 && (int32_t)(GetTickCount() - s_loss_bonus_drop_at) >= 0) {
        s_loss_bonus--;
        s_loss_bonus_drop_at = GetTickCount() + 5000;
    }
    int peer_bonus = 0;
    for (int i = 0; i < s_npeers; ++i) if (s_peer[i].bonus > peer_bonus) peer_bonus = s_peer[i].bonus;
    int want = (int)((s_rtt_est * 0.5f + 10.0f) / (float)FRAME_MS + 0.999f) + 2 + peer_bonus;
    if (s_slots > 2) want += 1;   /* through the host: one hop more */
    if (want < MIN_DELAY) want = MIN_DELAY;
    if (want > MAX_DELAY) want = MAX_DELAY;
    if (want > s_send_delay) {
        s_send_delay = want;
        s_delay_drop_at = GetTickCount() + 3000;
    } else if (want < s_send_delay && (int32_t)(GetTickCount() - s_delay_drop_at) >= 0) {
        s_send_delay--;
        s_delay_drop_at = GetTickCount() + 3000;
    }
}

static double now_ms(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

static void stats_tick(void) {
    s_stat_frames++;
    if (GetTickCount() - s_stat_start < 10000u) return;
    if (s_work_n)
        say("  this PC per frame (without waiting): average %.1f ms, worst %.1f ms, %u frames over 18 ms (60 Hz), %u over 21 ms (50 Hz)",
            s_work_sum / s_work_n, s_work_max, s_work_over18, s_work_over21);
    int peer_bonus = 0;
    for (int i = 0; i < s_npeers; ++i) if (s_peer[i].bonus > peer_bonus) peer_bonus = s_peer[i].bonus;
    say("last 10 s: %u frames, waited %u times (%u ms, longest %u ms), round trip %.0f ms, buttons %d frames late (others ask %d more), %u UDP packets",
        s_stat_frames, s_stat_waits, s_stat_wait_ms, s_stat_wait_max, s_rtt_est, s_send_delay, peer_bonus, s_stat_udp);
    s_stat_start = GetTickCount();
    s_stat_waits = s_stat_wait_ms = s_stat_wait_max = s_stat_udp = s_stat_frames = 0;
    s_work_sum = s_work_max = 0.0;
    s_work_n = s_work_over18 = s_work_over21 = 0;
}

/* wait for every other player's buttons of a frame (resending ours now and
 * then: another PC may be waiting for them, and a lost packet must not leave
 * both waiting); 0 when the session ended */
static double s_load_waited;         /* ms, since the last load_tick */
static int wait_remote_(uint32_t frame);
static int wait_remote(uint32_t frame) {
    const double t = now_ms();
    const int ok = wait_remote_(frame);
    s_load_waited += now_ms() - t;
    return ok;
}
static int wait_remote_(uint32_t frame) {
    const DWORD t0 = GetTickCount();
    int resent = 0;
    while (!remote_ready(frame)) {
        if (!net_poll()) return 0;
        if (s_state_in) return 0;   /* the host sent the game again */
        if (remote_ready(frame)) break;
        if (GetTickCount() - t0 > (s_role == ROLE_JOIN && s_slots > 2 ? 15000u : 10000u)) {
            int who = 0;
            for (int s = 0; s < s_slots; ++s) if (s != s_slot && !slot_ready(s, frame)) { who = s + 1; break; }
            Peer* stuck = peer_of_slot(who - 1);
            if (stuck && can_go_on()) { peer_gone((int)(stuck - s_peer)); continue; }
            char why[64];
            snprintf(why, sizeof why, "player %d stopped answering", who);
            close_all(1, why);
            return 0;
        }
        if (GetTickCount() - t0 >= (DWORD)(2 + 8 * resent)) { resent++; udp_send(); }
        Sleep(0);
    }
    return 1;
}
#endif

static void neutral(PSXModPad* p) {
    p->buttons = 0xFFFFu;
    p->lx = p->ly = p->rx = p->ry = 0x80u;
    p->analog = 0; p->connected = 1;
}

/* the state the plugins keep outside the PlayStation's memory, at each tick */
#define STATES 32u
static struct { uint8_t* data; uint32_t tick, local; } s_states[STATES];
static uint32_t host_state_size(void) { return tj_state_size() + tj_state_more_size(); }
static void host_state_get(uint8_t* out) { tj_state_save(out); tj_state_more_save(out + tj_state_size()); }
static void host_state_put(const uint8_t* in) { tj_state_load(in); tj_state_more_load(in + tj_state_size()); }
/* What goes with the state the host sends: taken at the instant the console's
 * is, and put back at the instant that is restored -- by the host too. Some
 * frames later the 60 fps' half step could be the other one, and the two PCs
 * went on one step apart. */
static uint8_t* s_start_state;
/* between two pictures: while the game waits for the drawing or the screen. In
 * the middle of a picture the lists it was filling and what the plugins hold for
 * them would not match. */
static int state_site(uint32_t pc) {
    pc |= 0x80000000u;
    return !session_on() || pc == 0x80013948u || (pc >= 0x8001E7D0u && pc < 0x8001E830u);
}
static void state_hook(int restored) {
    if (restored) tj_busy_none();
    if (!restored && s_state == ST_SEND) {
        if (!s_start_state) s_start_state = malloc(host_state_size());
        if (s_start_state) host_state_get(s_start_state);
    } else if (restored && s_start_state && (s_state == ST_RELOAD || (s_state == ST_LOAD && s_join_loading))) {
        host_state_put(s_start_state);
        free(s_start_state);
        s_start_state = NULL;
    }
}

/* the machine went back: tick T holds the frames below T, frame T is next */
static double s_rb_replay_ms, s_rb_replay_start;
static uint32_t s_rb_replay_frames;
static double rb_now_ms(void) { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return (double)c.QuadPart * 1000.0 / (double)f.QuadPart; }
static uint32_t s_rb_inside;         /* rewinds asked for in the middle of a call of ours */
static void rb_loaded(uint32_t tick) {
    s_rb_replay_start = rb_now_ms();
    s_frame = tick;
    s_rb_inside += tj_busy_none() != 0;
    const uint32_t i = tick % STATES;
    if (s_states[i].tick == tick + 1u && s_states[i].data) {
        host_state_put(s_states[i].data);
        if (s_states[i].local == tj_state_local_size()) tj_state_local_load(s_states[i].data + host_state_size());
    }
    else say("rollback: the plugins' state of tick %u is missing", tick);
}
static void rb_saved(uint32_t tick) {
    const uint32_t i = tick % STATES;
    if (s_states[i].data && s_states[i].local != tj_state_local_size()) { free(s_states[i].data); s_states[i].data = NULL; }
    if (!s_states[i].data) s_states[i].data = malloc(host_state_size() + tj_state_local_size() + 16u);
    if (!s_states[i].data) return;
    s_states[i].local = tj_state_local_size();
    host_state_get(s_states[i].data);
    tj_state_local_save(s_states[i].data + host_state_size());
    s_states[i].tick = tick + 1u;
}

/* Everything the console's pad reply carries: the analog flag too (a guess
 * kept digital where the real pad was analog gives the game another pad type
 * and its pad buffers part, with no rollback to correct them). */
static int pad_same(const PSXModPad* a, const PSXModPad* b) {
    return a->buttons == b->buttons && a->lx == b->lx && a->ly == b->ly && a->rx == b->rx && a->ry == b->ry &&
           a->analog == b->analog && a->connected == b->connected;
}

/* Straight from the console's memory, eight bytes at a time: word by word through the plugins'
 * door it was the longest frame of every two seconds on a slow PC. */
extern uint8_t* memory_get_ram_ptr(void);
static uint64_t sum_range(uint64_t h, uint32_t a, uint32_t end) {
    const uint8_t* ram = memory_get_ram_ptr();
    for (; a + 8u <= end; a += 8u) {
        uint64_t w;
        memcpy(&w, ram + (a & 0x7FFFFFu), 8);
        h = (h ^ w) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 32;
    }
    for (; a < end; a += 4u) h = (h ^ psx_mod_read_word(a)) * 0x9E3779B97F4A7C15ull;
    return h;
}
static uint32_t rb_crc(void) {
    uint64_t h = 2166136261u;
    skip_list();
    uint32_t a = 0x80010000u;
    const uint32_t top = CHECK_END;
    for (int i = 0; i < s_nskip && a < top; ++i) {
        if (s_skip[i].lo > a) h = sum_range(h, a, s_skip[i].lo < top ? s_skip[i].lo : top);
        const uint32_t to = (s_skip[i].hi + 3u) & ~3u;
        if (to > a) a = to;
    }
    if (a < top) h = sum_range(h, a, top);
    for (int i = 0; tj_players() > 2 && k_more[i][0]; ++i) h = sum_range(h, k_more[i][0], k_more[i][1]);
    return (uint32_t)(h ^ h >> 32);
}

/* What a match is made of: the characters (place, health, weapons, what they do), the objects (place,
 * kind, model, state), the power-ups, the clock. The rest of the memory holds leftovers too: the game
 * fills in part of a new object only, and in the rest stays what was there, often a character's old
 * packets, other on every PC. The matches were the same, and yet the host's game was sent again: a
 * stop of three seconds, in the middle of level 12. Only what counts sends it now. A real difference
 * anywhere else gets into these sooner or later. */
static uint32_t rb_crc_match(void) {
    uint64_t h = 88172645463325252ull;
    for (int i = 0; i < tj_players(); ++i) {
        const uint32_t p = tj_actor(i);
        h = sum_range(h, p, p + 308u);
        h = sum_range(h, p + 320u, p + 400u);
        h = sum_range(h, p + 520u, p + 592u);
        h = sum_range(h, p + 656u, p + 0x428u);
    }
    h = sum_range(h, 0x8006B154u, 0x8006B164u);
    h = (h ^ psx_mod_read_word(0x8006B104u)) * 0x9E3779B97F4A7C15ull;
    const uint32_t heap = psx_mod_read_word(HEAP_PTR);
    if (heap >= 0x80010000u && heap < 0x80800000u) {
        const uint32_t end = psx_mod_read_word(heap + 4u);
        uint32_t at = psx_mod_read_word(heap);
        for (int guard = 0; guard < 4096 && at >= 0x80010000u && at < end && at < CHECK_END; ++guard) {
            const uint32_t head = psx_mod_read_word(at), bytes = head & 0x7FFFFFFCu, o = at + 4u;
            if (head >> 31 && bytes == 300u) {       /* an object: only what the game always fills in */
                const uint64_t place = (uint64_t)psx_mod_read_half(o) << 32 | (uint64_t)psx_mod_read_half(o + 2u) << 16 | psx_mod_read_half(o + 4u);
                h = (h ^ place) * 0x9E3779B97F4A7C15ull;
                h = (h ^ ((uint64_t)psx_mod_read_word(o + 176u) << 32 | o)) * 0x9E3779B97F4A7C15ull;
                h = (h ^ ((uint64_t)psx_mod_read_word(o + 232u) << 16 | psx_mod_read_half(o + 236u))) * 0x9E3779B97F4A7C15ull;
                h ^= h >> 32;
            }
            at += bytes + 4u;
        }
    }
    return (uint32_t)(h ^ h >> 32);
}

/* the game's buttons of a frame. The session's first frames go from the main
 * menu into the game's TWO PLAYER mode by themselves, the same on both PCs. */
static struct { int32_t mask; } s_lost;      /* the game's players whose PC is gone */
/* The start of a session: once the host's game is on every PC all stand still in the menu
 * until the host presses X (1), then the menu goes into MULTIPLAYER by itself (2). Counted
 * by the frames played, the same on every PC; what is seen of it is laid over the picture
 * (tomjerry_outside.c), so that each PC can say what it likes. */
static struct { int32_t on; uint32_t up, from, epoch, still; } s_in;      /* still: after the menu has drawn its list */
static uint32_t s_in_total;          /* host: how much it sent of its game to each */
static int s_in_here;                /* the PCs whose buttons have come since */
/* The PCs do not get there together: who loaded sooner runs ahead into the window, stands and
 * jolts until the others are level with it (115 times in the user's match, in the choice of
 * the characters). So X counts only once all have gone on evenly for a second. Each PC's own
 * affair: what it keeps back is its own button, before it is sent. */
static uint32_t s_in_calm;
/* test (TJ_ONLINE_FRAMES): a sum of every part of the machine a snapshot holds, or should */
static uint32_t part_sum(const void* p, uint32_t n) { const uint8_t* b = (const uint8_t*)p; uint32_t h = 2166136261u; while (n--) h = (h ^ *b++) * 16777619u; return h; }
static void parts_line(FILE* ff) {
    extern uint32_t g_psx_icache_tv[1024];
    extern void timers_get_snapshot(uint16_t*, uint32_t*, uint16_t*, int32_t*, uint32_t*);
    extern void psx_cycles_service_point(uint64_t*, uint64_t*);
    extern uint64_t psx_cycles_overclock_rem(void), psx_audio_unpumped_cycles(void);
    extern void interrupts_rb_get(uint64_t v[4]);
    extern uint32_t spu_cd_audio_pending(void);
    static uint8_t buf[1u << 20];
#define PART(x) { extern uint32_t x##_snapshot_bytes(void); extern void x##_snapshot_write(uint8_t*); const uint32_t n = x##_snapshot_bytes(); if (n <= sizeof buf) { x##_snapshot_write(buf); fprintf(ff, " %08X", part_sum(buf, n)); } else fprintf(ff, " big"); }
    struct { uint16_t c[4], t[4]; uint32_t m[3], f[3]; int32_t q[3]; } tm;
    uint64_t v[4], a, b;
    memset(&tm, 0, sizeof tm);
    timers_get_snapshot(tm.c, tm.m, tm.t, tm.q, tm.f);
    interrupts_rb_get(v);
    psx_cycles_service_point(&a, &b);
    fprintf(ff, " | %08X %08X", part_sum(g_psx_icache_tv, sizeof g_psx_icache_tv), part_sum(&tm, sizeof tm));
    PART(dma) PART(cdrom) PART(spu) PART(gpu) PART(sio)
    fprintf(ff, " %u %u %u %u %u %u %u %u", (unsigned)psx_cycles_overclock_rem(), (unsigned)a, (unsigned)b, (unsigned)v[0], (unsigned)v[1], (unsigned)v[2], (unsigned)psx_audio_unpumped_cycles(), spu_cd_audio_pending());
#undef PART
}
static int in_settled(void) { return s_in_calm >= 60u || s_frame > 1200u; }
static void in_level(float lead, float spread, int stalled) {
    static LARGE_INTEGER last;
    static int trace = -1;
    LARGE_INTEGER now, hz;
    QueryPerformanceCounter(&now); QueryPerformanceFrequency(&hz);
    const double ms = last.QuadPart ? (double)(now.QuadPart - last.QuadPart) * 1000.0 / (double)hz.QuadPart : 0.0;
    last = now;
    if (trace < 0) trace = env_on("TJ_ONLINE_TRACE");
    if (trace && (stalled || ms > 24.0) && s_frame < 6000u)
        say("trace: frame %u%s took %.1f ms%s, lead %.1f, spread %.1f", s_frame, s_in.on == 1 ? " (start)" : in_match() ? " (match)" : " (menu)", ms, stalled ? ", waited" : "", lead, spread);
    if (s_in.on != 1) return;
    if (s_frame < 30u || stalled || ms > 28.0 || spread > 2.4f || lead > 1.0f || lead < -1.6f) { if (!in_settled()) s_in_calm = 0; }
    else ++s_in_calm;
}
static void frame_pads(PSXModPad pads[2], const PSXModPad* all, uint32_t f) {
    const int menu = psx_mod_read_word(MENU_CODE_AT) == MENU_CODE;
    if (menu) {                              /* between two matches: the ones left move up */
        int n = 0, was = s_order.n;
        for (int i = 0; i < was; ++i) if (all[s_order.slot[i]].connected) s_order.slot[n++] = s_order.slot[i];
        if (n != was) {
            s_order.n = n;
            g_tj_four.n = n < 2 ? 2 : n;
            if (!psx_modrb_resimulating()) say("%d players from here on", n);
        }
    }
    s_lost.mask = 0;
    for (int i = 0; i < MAX_PLAYERS; ++i) {
        PSXModPad p;
        if (i < s_order.n) p = all[s_order.slot[i]]; else neutral(&p);
        if (!p.connected) s_lost.mask |= 1 << i;
        p.connected = 1;
        if (i < 2) pads[i] = p; else s_extra[i - 2] = p;
    }
    if (g_tj_pauser >= 2) { pads[1] = s_extra[g_tj_pauser - 2]; tj_pauser_pad(&pads[1]); }
    else if (menu && !tj_four_page_shown())  /* in the menus the third and fourth move what the second does */
        for (int i = 0; i < 2; ++i) pads[1].buttons &= s_extra[i].buttons;
    if (f == 0u && s_epoch == 1u) { s_in.on = 1; s_in.up = 0; s_in.epoch = 1u; s_in.from = 0; }
    if (!s_in.on) return;
    if (s_in.epoch != s_epoch) { s_in.epoch = s_epoch; s_in.from = f; s_in.up = 0; }      /* the host's game was sent again */
    s_in.still = s_in.on == 1 && f - s_in.from >= 24u;
    if (s_in.on == 1) {
        const int press = !(all[0].buttons & BTN_CROSS);
        if (!press && f >= 8u) s_in.up = 1u;
        else if (press && s_in.up) { s_in.on = 2; s_in.from = f; s_in.still = 0; }
    }
    const uint32_t k = s_in.on == 2 ? f - s_in.from : 0u;
    for (int i = 0; i < 2; ++i) { neutral(&pads[i]); pads[i].connected = 1; }
    for (int i = 0; i < 2; ++i) { neutral(&s_extra[i]); s_extra[i].connected = 1; }
    if (k >= 2u && k < 34u) psx_mod_write_half(SELECTION, 1u);
    if (k >= 28u && k < 32u) pads[0].buttons = (uint16_t)~0x4000u;
    if (k >= 40u) s_in.on = 0;
}

#if defined(_WIN32)
/* Confirm the frames whose real buttons are all here and equal the ones
 * played; returns the first frame played with other buttons, or 0xFFFFFFFF. */
static uint32_t rb_confirm(void) {
    while (s_rb_confirmed < s_frame) {
        const uint32_t g = s_rb_confirmed;
        if (!remote_ready(g)) break;
        for (int s = 0; s < s_slots; ++s) {
            if (s == s_slot) continue;
            if (s_used_tag[g % RING] == g + 1 && !pad_same(&s_used[s][g % RING], &s_pad[s][g % RING])) return g;
        }
        for (int s = 0; s < s_slots; ++s)
            if (s != s_slot && g >= s_last_frame[s]) { s_last[s] = s_pad[s][g % RING]; s_last_frame[s] = g; }
        s_rb_confirmed++;
    }
    return 0xFFFFFFFFu;
}

/* once a live frame: what the one before cost (see load_say) */
static void load_tick(void) {
    extern uint64_t g_frame_pacer_idle_ticks;
    static double last, all, work, waited, replayed;
    static uint64_t idle;
    static uint32_t n, slow;
    LARGE_INTEGER hz;
    QueryPerformanceFrequency(&hz);
    const double t = now_ms(), rested = (double)(g_frame_pacer_idle_ticks - idle) * 1000.0 / (double)hz.QuadPart;
    idle = g_frame_pacer_idle_ticks;
    if (s_frame > 1u && t - last < 1000.0) {
        const double w = t - last - rested - s_load_waited;
        all += t - last; work += w; waited += s_load_waited; ++n;
        if (w > 1000.0 / 60.0) ++slow;
    } else n = slow = 0, all = work = waited = 0.0, replayed = s_rb_replay_ms;
    last = t;
    s_load_waited = 0.0;
    if (n < 600u) return;
    uint32_t w[5] = { (uint32_t)(all * 1000.0 / n), (uint32_t)(work * 1000.0 / n), (uint32_t)((s_rb_replay_ms - replayed) * 1000.0 / n), (uint32_t)(waited * 1000.0 / n), slow };
    load_say(s_slot + 1, w);
    s_work_mine = (float)w[1] / 1000.0f;
    send_msg_all(MSG_LOAD, w, sizeof w);
    n = slow = 0;
    all = work = waited = 0.0;
    replayed = s_rb_replay_ms;
}

extern int psx_modrb_resim_unseen(void);
static double s_rb_unseen_ms;
static uint32_t s_rb_unseen;
static void rb_step(PSXModPad pads[2], PSXModPad mine) {
    if (s_frame == 0 && !psx_modrb_enabled()) {
        for (uint32_t i = 0; i < STATES; ++i) s_states[i].tick = 0;
        psx_modrb_set_saved(rb_saved);
        {
            extern int (*g_psx_lite_ram_hole)(const uint8_t*, uint32_t*, uint32_t*);
            s_big_ram = tj_ram_end() >= 0x80800000u;
            g_psx_lite_ram_hole = env_on("TJ_ONLINE_WHOLE") ? NULL : free_middle;
        }
        psx_modrb_enable(rb_loaded);
        s_rb_confirmed = 0;
        memset(s_used_tag, 0, sizeof s_used_tag);
        for (int s = 0; s < MAX_PLAYERS; ++s) { neutral(&s_last[s]); s_last_frame[s] = 0; }
        s_in_calm = 0;
        for (int i = 0; i < MAX_PLAYERS; ++i) s_early[i] = 0.0f;
        for (int i = 0; i < s_npeers; ++i) s_peer[i].early = 0x5294u;      /* 1 all: neither early nor late, until told */
        s_rb_rollbacks = s_rb_deepest = s_rb_stalls = s_rb_guessed = s_rb_slowed = 0;
        s_rb_ahead_avg = 0.0f;
        memset(s_rbc_mine_f, 0, sizeof s_rbc_mine_f);
        for (int i = 0; i < MAX_PEERS; ++i) { memset(s_peer[i].rbc_f, 0, sizeof s_peer[i].rbc_f); s_peer[i].ahead = 0.0f; s_peer[i].differs = 0; }
        s_rbc_sent = 0;
        for (int s = 0; s < MAX_PLAYERS; ++s)
            for (int i = 0; i < s_delay; i++) s_at[s][i % RING] = GetTickCount();
        say("rollback play, %d players (own buttons %d frames late, window %d frames)", s_slots, RB_LOCAL_DELAY, RB_WINDOW);
    }
    {   /* test: this PC is so many ms late from the start, as one that loads for longer */
        static int late = -1;
        if (late < 0) { const char* v = getenv("TJ_ONLINE_LATE"); late = v ? atoi(v) : 0; }
        if (late > 0 && s_frame == 2u && !psx_modrb_resimulating()) Sleep((DWORD)late);
        /* test: and so many ms slower with every frame, as a weaker one */
        extern void psx_mod_pacer_shift_ms(double ms);
        static double slow = -1.0;
        if (slow < 0.0) { const char* v = getenv("TJ_ONLINE_SLOW"); slow = v ? atof(v) : 0.0; }
        if (slow > 0.0 && !psx_modrb_resimulating()) psx_mod_pacer_shift_ms(slow);
    }
    const int resim = psx_modrb_resimulating();
    if (!resim && s_rb_replay_start > 0.0) {   /* a replay just ended */
        s_rb_replay_ms += rb_now_ms() - s_rb_replay_start;
        s_rb_replay_start = 0.0;
    }
    {   /* the frames of a replay that nobody sees, apart: a long one is made of them */
        static double t;
        const double now = resim ? rb_now_ms() : 0.0;
        if (t > 0.0 && resim) { s_rb_unseen_ms += now - t; s_rb_unseen++; }
        t = resim && psx_modrb_resim_unseen() ? now : 0.0;
    }
    if (resim) s_rb_replay_frames++;
    else load_tick();
    if (!net_poll()) return;
    if (!resim) {   /* this player's buttons, fixed once sent */
        const uint32_t ahead = s_frame + (uint32_t)RB_LOCAL_DELAY;
        while ((int32_t)(ahead - s_last_sent) > 0) {
            s_last_sent++;
            local_store(s_last_sent, &mine);
            PadMsg m = { s_last_sent, PAD_TAG(s_slot), mine };
            if (!send_msg_all(MSG_PAD, &m, sizeof m)) { close_all(1, "the connection broke"); return; }
        }
        udp_send();
    }
    uint32_t bad = rb_confirm();
    /* too far ahead of what the others confirmed: wait, as lockstep does */
    int stalled = 0;
    if (!resim && bad == 0xFFFFFFFFu && s_frame - s_rb_confirmed >= (uint32_t)RB_WINDOW) {
        s_rb_stalls++;
        stalled = 1;
        if (!wait_remote(s_rb_confirmed)) return;
        bad = rb_confirm();
    }
    if (!resim) {
        /* All the PCs see about the same network delay, so the one that is
         * further past its confirmed frames is simply ahead in time: it gives
         * the slowest a little of each frame to catch up (otherwise it would
         * run into the window and stop in jolts). */
        /* (below 0: so many frames of the others' buttons are here early. Without it the one
         * that waits for nothing said 0, the other 0.8, and nobody gave way: that one guessed
         * every frame of the match) */
        int now = (int)(s_frame - s_rb_confirmed);
        if (!now) while (now > -8 && remote_ready(s_frame + (uint32_t)-now)) --now;
        s_rb_ahead_avg = s_rb_ahead_avg * 0.9f + (float)now * 0.1f;
        float peer_ahead = 1e9f;
        for (int i = 0; i < s_npeers; ++i) if (s_peer[i].ahead < peer_ahead) peer_ahead = s_peer[i].ahead;
        if (!s_npeers) peer_ahead = s_rb_ahead_avg;
        float lead = (s_rb_ahead_avg - peer_ahead) * 0.5f;   /* frames */
        {
            float most = s_rb_ahead_avg, least = s_rb_ahead_avg;
            for (int i = 0; i < s_npeers; ++i) { if (s_peer[i].ahead > most) most = s_peer[i].ahead; if (s_peer[i].ahead < least) least = s_peer[i].ahead; }
            in_level(lead, most - least, stalled);
        }
        {   /* This PC's buttons leave s_rb_local frames late, which the player feels: no more of it than
             * the others need to have them in time (they guess otherwise, and go back at every button).
             * Judged in the match alone: while a level loads they are late for other reasons, and a
             * frame added then stayed for the whole match. Each PC decides for its own, any time. */
            static uint32_t since, calm, tight, bottom_at;
            static int bottom;
            for (int i = 0; i < s_slots; ++i) {
                if (i == s_slot) continue;
                int n = 0;
                if (slot_ready(i, s_frame)) while (n < 8 && slot_ready(i, s_frame + (uint32_t)n)) ++n;
                else while (n > -8 && s_frame > (uint32_t)(1 - n) && !slot_ready(i, s_frame - (uint32_t)(1 - n))) --n;
                /* Down at once, up again slowly: what counts is the buttons that come late now and
                 * then. The plain average hid them (2.8 frames early, so a frame less of margin, and
                 * from there hundreds of rollbacks in a match where 3 frames gave a dozen). */
                static int plain = -1;
                if (plain < 0) plain = getenv("TJ_ONLINE_OLD_EARLY") != NULL;
                const float k = plain ? 0.05f : (float)n < s_early[i] ? 0.25f : 0.01f;
                s_early[i] += ((float)n - s_early[i]) * k;
            }
            if (s_frame < 60u) { since = calm = tight = 0; bottom = 2; bottom_at = 0; }
            if (!in_match() || tj_ready_holding() || stalled) since = calm = tight = 0;
            else if (++since >= 180u && since % 60u == 0u) {
                const float early = early_own();
                calm = early > 1.6f ? calm + 1u : 0u;
                tight = early < 0.45f ? tight + 1u : 0u;
                if (s_frame - bottom_at > 10800u) bottom = 2;
                if (tight >= 2u && s_rb_local < RB_LOCAL_MOST) {
                    ++s_rb_local; bottom = s_rb_local; bottom_at = s_frame; since = calm = tight = 0;      /* (no to and fro) */
                    say("own buttons %d frames late from here (they came too late: %.1f)", s_rb_local, early);
                } else if (calm >= (getenv("TJ_ONLINE_OLD_EARLY") ? 3u : 8u) && s_rb_local > bottom) {
                    --s_rb_local; since = calm = tight = 0;
                    say("own buttons %d frames late from here (they came early: %.1f)", s_rb_local, early);
                }
            }
        }
        {   /* test: this PC believes it is so many frames further, outside a match */
            static float test = -1.0f;
            if (test < 0.0f) { const char* v = getenv("TJ_ONLINE_LEAD"); test = v ? (float)atof(v) : 0.0f; }
            if (test > 0.0f && !in_match()) lead = test;
        }
        const int start = s_in.on == 1 && !in_settled();      /* (nobody plays yet: at once, whatever the sound) */
        if (!in_match() && s_frame > (start ? 20u : 120u)) {
            /* loading, the book, the menus: catch up (a still picture hides it), so a
             * match starts with the PCs together and needs no slowing while the players
             * move (a level takes each PC its own time to load). The sound is made with
             * the pictures: only what is stored of it may be used up, or the music slows
             * down (the slower PC is a frame or more behind all the time: giving way to
             * it with every picture was three quarters of the speed, for good). */
            extern void psx_mod_pacer_shift_ms(double ms);
            double fill = 0.0, target = 0.0, corr;
            uint64_t under, over;
            int legacy = 1, rate;
            const int sound = psx_audio_out_stats(&fill, &target, &under, &over, &corr, &legacy, &rate) && !legacy;
            const double spare = sound ? fill - target * 0.6 : 16.0;
            /* Far ahead (the other took longer to load) this PC runs into the window and waits there,
             * which empties the sound for good: sparing it meant never giving way, and the menus went
             * on in jolts until the match. Then once, whatever the sound: a third of a second. */
            const int far_ahead = (lead >= 2.5f || start) && !getenv("TJ_ONLINE_OLD_MENU");
            if (lead >= (start ? 0.6f : 1.0f) && (spare > 0.0 || far_ahead)) {
                const double ms = lead > 2.0f ? 16.0 : (double)lead * 4.0;
                psx_mod_pacer_shift_ms(ms < spare || far_ahead ? ms : spare);
                s_rb_slowed++;
            }
        } else if (lead >= 0.4f && s_frame > 120u) {
            extern void psx_mod_pacer_shift_ms(double ms);
            /* half a ms per frame of lead; past two frames the other PC is not a little behind but too
             * slow for full speed (4 ms short of a frame, 49 frames a second, in the user's match): with
             * 2 ms at most this one ran into the window and stood still hundreds of times. Up to 8. */
            double give = lead <= 2.0f ? (double)lead * 0.5 : 1.0 + ((double)lead - 2.0) * 1.5;
            psx_mod_pacer_shift_ms(give > 8.0 ? 8.0 : give);
            s_rb_slowed++;
        }
    }
    {   /* test (TJ_ONLINE_REDO): one frame back every time a frame of a match ends in the middle of a drawing of ours */
        static int s_redo = -1;
        extern int g_tj_pass, tj_letters_waiting(void);
        static int s_redo_pass;          /* 2: the views of players 3 and 4 only, 3: the same, marks put back; 4, 5: the message's letters */
        if (s_redo < 0) { s_redo = env_on("TJ_ONLINE_REDO"); s_redo_pass = s_redo ? *getenv("TJ_ONLINE_REDO") - '1' : 0; }
        if (s_redo_pass == 5 && !resim && bad == 0xFFFFFFFFu && s_frame > 70u) { static int deep; if (!deep) deep = env_on("TJ_ONLINE_DEEP") ? atoi(getenv("TJ_ONLINE_DEEP")) : 3; if (deep <= 3 || s_frame % 5u == 0u) bad = s_frame - 1u - s_frame / 5u % (uint32_t)deep; }      /* 6: every frame, one to three back */
        else if (s_redo && s_redo_pass != 5 && !resim && bad == 0xFFFFFFFFu && s_frame > 60u && in_match() && (s_redo_pass > 2 ? tj_letters_waiting() : s_redo_pass ? g_tj_pass : tj_busy_any())) {
            static uint32_t n;
            bad = s_frame - 1u;
            say("test: frame %u done again (%u), extra views %d", bad, ++n, g_tj_pass);
        }
    }
    if (!resim && bad != 0xFFFFFFFFu && s_rb_refused && s_keep && in_match()) s_rb_refused = 0;
    if (!resim && bad != 0xFFFFFFFFu && !s_rb_refused) {
        /* frame `bad` was played with a wrong guess: back to the tick that
         * holds the frames below it, at the end of this boundary */
        /* (a tick without a snapshot: from the newest one before it; the
         * frames in between are replayed with the buttons already confirmed) */
        const uint32_t from = psx_modrb_snapshot_at_or_before(bad);
        if (!from || s_frame - from >= (uint32_t)RING - 4u || !psx_modrb_rewind(from)) {
            PsxModRbStats st;
            psx_modrb_get_stats(&st);
            say("rollback refused: frame %u wrong, now %u, tick %u, snapshots %u (failed %u), loads %u (failed %u), held %d",
                bad, s_frame, psx_modrb_tick(), (unsigned)st.saves, (unsigned)st.save_failures, (unsigned)st.loads,
                (unsigned)st.load_failures, psx_modrb_can_rewind(bad));
            if (s_keep && in_match()) {      /* what was played stays played, here */
                for (uint32_t g = bad; g < s_frame; ++g) for (int s = 0; s < s_slots; ++s)
                    if (s != s_slot && slot_ready(s, g)) s_used[s][g % RING] = s_pad[s][g % RING];
            } else {
            /* not the end: all go on from the host's game, sent again (the
             * frames until it comes are played on, and then replaced) */
            s_rb_refused = 1;
            if (s_role == ROLE_HOST) { s_resync_wanted = 1; s_resync_at = GetTickCount() - 4000u; }
            else { const uint32_t z = s_frame; send_msg_all(MSG_RESYNC, &z, 4); }
            }
        } else {
            s_rb_rollbacks++;
            if (s_frame - from > s_rb_deepest) s_rb_deepest = s_frame - from;
        }
    }
    /* this frame's buttons */
    const uint32_t f = s_frame;
    /* A guess must be one the machine can take back: with no snapshot at or
     * before this frame yet (the first frames of the session), wait for the
     * real buttons as lockstep does. */
    if (!resim && !remote_ready(f) && !psx_modrb_snapshot_at_or_before(f)) {
        if (!wait_remote(f)) return;
    }
    PSXModPad all[MAX_PLAYERS];
    int guessed = 0;
    for (int s = 0; s < MAX_PLAYERS; ++s) {
        if (s >= s_slots) { neutral(&all[s]); continue; }
        if (s == s_slot) { all[s] = s_pad[s][f % RING]; continue; }
        if (slot_ready(s, f)) {
            all[s] = s_pad[s][f % RING];
            if (f >= s_last_frame[s]) { s_last[s] = all[s]; s_last_frame[s] = f; }
        } else {
            all[s] = s_last[s];
            guessed = 1;
        }
        s_used[s][f % RING] = all[s];
    }
    if (guessed && !resim) s_rb_guessed++;
    s_used_tag[f % RING] = f + 1;
    frame_pads(pads, all, f);

    /* the checksum of the game before frame f, sent once every frame below f
     * is confirmed (a replay through f computes it again) */
    {   /* test (TJ_ONLINE_REDO=6): is a frame played again the same as it was? */
        extern uint64_t psx_cycle_count;
        static struct { uint32_t f; uint64_t cycles; uint32_t* ram; } was[8];
        static int on = -1, said;
        if (on < 0) on = env_on("TJ_ONLINE_REDO") && *getenv("TJ_ONLINE_REDO") == '6';
        if (on && f > 60u) {
            const uint32_t k = f % 8u, words = (0x80200000u - 0x80010000u) / 4u;
            if (!was[k].ram) was[k].ram = (uint32_t*)calloc(words, 4u);
            const uint32_t* now = (const uint32_t*)(memory_get_ram_ptr() + 0x10000u);
            if (was[k].f == f && resim && said < 400) {
                skip_list();
                int n = 0;
                for (uint32_t i = 0; i < words; ++i) if (now[i] != was[k].ram[i]) {
                    const uint32_t a = 0x80010000u + 4u * i, to = skipped(a);
                    if (to) { i = (to - 0x80010000u) / 4u - 1u; continue; }
                    if (n++ < 12) fprintf(stdout, "REDO frame %u: %08X was %08X now %08X\n", f, a, was[k].ram[i], now[i]);
                }
                if (n || was[k].cycles != psx_cycle_count) { ++said; fprintf(stdout, "REDO frame %u (step %u, match %d, pause %u): %d words, cycles %lld\n", f, psx_mod_read_word(0x8006B104u), in_match(), psx_mod_read_word(0x8006A69Cu), n, (long long)(psx_cycle_count - was[k].cycles)); fflush(stdout); }
            }
            was[k].f = f; was[k].cycles = psx_cycle_count; memcpy(was[k].ram, now, words * 4u);
        }
    }
    {   /* test (TJ_ONLINE_FRAMES): a line for every frame, the last one of each frame counts */
        static int on = -1;
        static FILE* ff;
        if (on < 0) on = env_on("TJ_ONLINE_FRAMES");
        if (on && f) {
            extern uint64_t psx_cycle_count;
            extern uint32_t interrupts_get_cycles_since_vblank(void);
            if (!ff) { char path[64]; snprintf(path, sizeof path, "online_frames_%s_p%d.txt", getenv("TJ_ONLINE_FRAMES"), s_slot + 1); ff = fopen(path, "w"); }
            if (ff) {
                fprintf(ff, "%u %llu %u %u %u %u %u %08X %08X %d %d", f, (unsigned long long)psx_cycle_count, interrupts_get_cycles_since_vblank(),
                        psx_mod_read_word(0x80033898u), psx_mod_read_word(0x8002AFA4u), psx_mod_read_word(0x8002AB70u), psx_mod_read_word(0x8006B104u),
                        f > 1500u ? rb_crc() : 0u, psx_mod_read_word(0x8006A69Cu), in_match(), resim);
                for (int i = 0; i < s_slots; ++i) fprintf(ff, " %04X", all[i].buttons);
                parts_line(ff);
                fprintf(ff, "\n");
                if (f % 60u == 0u) fflush(ff);
            }
        }
    }
    if (f && f % CHECK_EVERY == 0) {
        LARGE_INTEGER t0, t1, hz;
        QueryPerformanceCounter(&t0);
        if (env_on("TJ_ONLINE_DUMP")) {   /* test: the RAM of each check (a replay writes it again) */
            char path[96];
            snprintf(path, sizeof path, "online_ram_p%d_%u.bin", s_slot + 1, f);
            FILE* df = fopen(path, "wb");
            if (df) {
                for (uint32_t a = 0x80000000u, top = CHECK_END; a < top; a += 4) { uint32_t w = psx_mod_read_word(a); fwrite(&w, 4, 1, df); }
                fclose(df);
            }
        }
        {
            const uint32_t k = (f / CHECK_EVERY) & 1u;
            if (!s_rb_keep[k]) s_rb_keep[k] = (uint32_t*)malloc(RB_KEEP_WORDS * 4u);
            if (s_rb_keep[k]) {
                const uint32_t top = CHECK_END;
                if (top < CHECK_TOP) memset(s_rb_keep[k], 0, RB_KEEP_WORDS * 4u);
                memcpy(s_rb_keep[k], memory_get_ram_ptr() + 0x10000u, top - 0x80010000u);
                s_rb_keep_f[k] = f;
            }
        }
        s_rbc_mine[(f / CHECK_EVERY) % 8u] = rb_crc();
        s_rbm_mine[(f / CHECK_EVERY) % 8u] = in_match() ? rb_crc_match() : s_rbc_mine[(f / CHECK_EVERY) % 8u];
        s_rbc_mine_f[(f / CHECK_EVERY) % 8u] = f;
        QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&hz);
        s_check_ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)hz.QuadPart;
    }
    {
        const uint32_t next = s_rbc_sent + CHECK_EVERY;
        const uint32_t i = (next / CHECK_EVERY) % 8u;
        if (!resim && s_rbc_mine_f[i] == next && s_rb_confirmed >= next) {
            uint32_t body[3] = { next, s_rbc_mine[i], s_rbm_mine[i] };
            send_msg_all(MSG_CHECK, body, sizeof body);
            s_rbc_sent = next;
            for (int k = 0; k < s_npeers; ++k) rb_check_compare(&s_peer[k], next);
        }
    }
    {   /* what the graphics chip was sent that is no command: a list of drawings not as it should be */
        static uint32_t told;
        Gp0Undefined u;
        const uint32_t n = gpu_gp0_undefined(0, &u);
        if (n != told) {
            if (told < 50u || n / 1000u != told / 1000u)
                say("graphics: %u words that are no command (the last: %08X at %08X, after a %02X), frame %u%s", n, u.word, u.addr, u.opcode_before, f, resim ? ", in a replay" : "");
            told = n;
        }
    }
    if (!resim && f && f % 600u == 0u) {
        float peer_ahead = 0.0f;
        for (int i = 0; i < s_npeers; ++i) if (!i || s_peer[i].ahead > peer_ahead) peer_ahead = s_peer[i].ahead;
        if (s_rb_inside) say("rollback: %u of them in the middle of a drawing of ours", s_rb_inside);
        if (in_match()) say("the match is at step %u", psx_mod_read_word(0x8006B104u));
        say("rollback: %u rollbacks so far (deepest %u frames), %u frames guessed, %u waits, %u frames slowed; %.1f frames ahead of the confirmed ones (others up to %.1f)",
            s_rb_rollbacks, s_rb_deepest, s_rb_guessed, s_rb_stalls, s_rb_slowed, s_rb_ahead_avg, peer_ahead);
        PsxModRbStats st;
        psx_modrb_get_stats(&st);
        {
            uint32_t lo = 0, hi = 0;
            if (free_middle(memory_get_ram_ptr(), &lo, &hi)) say("rollback: %u KB of free memory left out of every copy", (hi - lo) / 1024u);
        }
        say("rollback cost: check %.2f ms, snapshot %.2f ms each, rewind %.2f ms, replay %.2f ms per frame replayed (%.2f where nobody sees it, %u of %u)", s_check_ms,
            st.saves ? st.save_ms / (double)st.saves : 0.0, st.loads ? st.load_ms / (double)st.loads : 0.0,
            s_rb_replay_frames ? s_rb_replay_ms / (double)s_rb_replay_frames : 0.0,
            s_rb_unseen ? s_rb_unseen_ms / (double)s_rb_unseen : 0.0, s_rb_unseen, s_rb_replay_frames);
    }
    s_frame++;
    test_ko();
    test_arm(); test_rubbish(); test_say();
    test_split();
}
#endif

#if defined(_WIN32)
static void online_pads(PSXModPad pads[2]) {
    take_request();
    if (!psx_modrb_resimulating()) ui_tick();
    if (s_view >= 0 && session_on() && in_match()) {   /* the own view: Jerry's is the upper one, whoever moves him */
        const int v = g_tj_four.n > 2 ? tj_watch_view(me()) : (me() & 1) ^ tj_cast_swapped();
        s_view_next = v;                               /* (3 and 4: with the next picture, and shown with its list, tj_online_list_view) */
        if (v != s_view && g_tj_four.n < 3) { s_view = v; view_session(1); }
    }
    if (g_tj_pauser >= 2 && !session_on()) {           /* here too: who paused moves the pause */
        if (!psx_mod_read_player_pad(g_tj_pauser, &pads[1])) neutral(&pads[1]);
        pads[1].connected = 1;
        pads[1].buttons = (uint16_t)~tj_four_buttons(g_tj_pauser);
        tj_pauser_pad(&pads[1]);
    }
    {   /* with no controller on port 2 the game greys TWO PLAYER; while the
         * online page or a session needs it, port 2 has one */
        extern void sio_set_pad_connected(int slot, int connected);
        static int s_p2_forced;
        const int need = s_ui != UI_IDLE || session_on();
        if (need && !pads[1].connected) {
            neutral(&pads[1]);
            s_p2_forced = 1;
        } else if (s_p2_forced && !need && main_menu_shown()) {
            s_p2_forced = 0;
            if (!pads[1].connected) sio_set_pad_connected(1, 0);
        }
    }
    if (s_abort_match && !session_on()) {
        /* back to the main menu, where the reason is told: out of the pause
         * (the match then ends, ui_tick), back from the pages before a match */
        neutral(&pads[0]);
        neutral(&pads[1]);
        if (s_ui_frame % 30u < 4u) {
            if (in_match()) { if (psx_mod_read_word(0x8006A69Cu) == 1u) pads[0].buttons = (uint16_t)~0x0008u; }
            else if (psx_mod_read_word(MENU_CODE_AT) == MENU_CODE && !main_menu_shown()) pads[0].buttons = (uint16_t)~0x1000u;
        }
    }
    if (!session_on() && in_match() && !psx_modrb_resimulating())
        for (int i = 0; i < 2; ++i) pads[i].buttons = (uint16_t)~tj_quick(i, (uint16_t)~pads[i].buttons);
    /* this PC's player: the pad on port 1 */
    PSXModPad mine = pads[0];
    mine.connected = 1;
    {   /* test (TJ_ONLINE_AUTOPAD): this player walks about, hits and throws by itself */
        static int s_autopad = -1;
        static uint32_t s_n, s_r = 12345u;
        static uint16_t s_b;
        if (s_autopad < 0) s_autopad = env_on("TJ_ONLINE_AUTOPAD") ? atoi(getenv("TJ_ONLINE_AUTOPAD")) : 0;
        if ((s_autopad == 1 || s_autopad == 4) && s_state != ST_PLAY && !main_menu_shown())        /* past the films, up to the menu */
            pads[0].buttons = s_ui_frame % 40u < 5u ? (uint16_t)~(s_ui_frame % 80u < 40u ? 0x0008u : BTN_CROSS) : 0xFFFFu;
        if (s_autopad && s_state == ST_PLAY && !psx_modrb_resimulating()) {
            if (s_n++ % (s_autopad == 3 ? 90u : env_on("TJ_ONLINE_BUSY") ? 5u : 20u) == 0u) {   /* 3: long walks, through the doors */
                static const uint16_t k[] = { 0x10u, 0x20u, 0x40u, 0x80u, 0x30u, 0x60u, 0xC0u, 0x90u };
                s_r = s_r * 1103515245u + 12345u + (uint32_t)s_slot;
                s_b = k[(s_r >> 16) & 7u];
                if (((s_r >> 20) & 3u) == 0u) s_b |= ((s_r >> 22) & 1u) ? 0x4000u : 0x8000u;
            }
            /* menus and the book: Cross now and then; the wait before a match too */
            if ((in_match() && tj_ready_holding()) || s_in.on == 1) mine.buttons = s_n % 200u < 6u ? (uint16_t)~BTN_CROSS : 0xFFFFu;
            else if (in_match()) { if (s_autopad != 4) { mine.buttons = (uint16_t)~s_b; mine.analog = 0; } }      /* 4: only the menus */
            else if (s_autopad == 1 || s_autopad == 4) mine.buttons = s_n % 60u < 6u && !main_menu_shown() ? (uint16_t)~BTN_CROSS : 0xFFFFu;   /* ready, both */
            if (!in_match() && env_on("TJ_ONLINE_LIFE") && tj_four_page_shown()) {     /* test: another character, down, less health, each his own */
                static uint32_t s_life;
                const uint32_t f = s_life++;
                if (f < 260u) mine.buttons = f < 90u && f >= 40u ? (uint16_t)~0x0020u : f >= 110u && f < 120u ? (uint16_t)~BTN_DOWN : f >= 140u && f < 160u + 20u * (uint32_t)s_slot ? (uint16_t)~0x0080u : 0xFFFFu;
            }
            if (in_match() && !tj_ready_holding() && env_on("TJ_ONLINE_AGAIN")) {      /* test: every 900 frames the pause, its last line, X */
                static uint32_t s_at;
                const uint32_t f = s_at++ % 900u;
                if (f >= 560u && f < 800u) mine.buttons = f - 600u < 6u ? 0xFFF7u : f - 660u < 6u ? (uint16_t)~BTN_UP : f - 720u < 6u ? (uint16_t)~BTN_CROSS : 0xFFFFu;
            }
            if (s_autopad == 3 && s_r >> 4 && (s_n / 7u + (uint32_t)s_slot) & 1u) mine.buttons &= (uint16_t)~0x0001u;   /* SELECT on and off, loading too: rollbacks */
        }
    }
    if (!psx_modrb_resimulating()) tj_watch_pad(s_state == ST_PLAY && in_match() ? me() : -1, &mine);
    if (s_state == ST_PLAY && s_in.on == 1 && !psx_modrb_resimulating()) {      /* Triangle: out of it again */
        static int s_up;
        if (mine.buttons & BTN_TRIANGLE) s_up = 1; else if (s_up) { s_up = 0; tj_online_cancel(); }
    }
    if (s_state == ST_PLAY && s_in.on == 1 && !in_settled()) mine.buttons |= BTN_CROSS;
    if (!psx_modrb_resimulating()) tj_settings_pad(&mine);
    if (s_state == ST_PLAY && in_match() && !psx_modrb_resimulating()) mine.buttons = (uint16_t)~tj_ready_pad(tj_quick(me(), (uint16_t)~mine.buttons));
    if (s_state == ST_PLAY && !psx_modrb_resimulating()) {
        /* The games differ (a check did not match): both go on from the
         * host's game, sent again -- a moment's pause instead of two
         * different games until the end */
        keep_tick();
        const int later = s_keep && in_match();
        if (s_resync_wanted && !later && s_role == ROLE_HOST && GetTickCount() - s_resync_at > 3000) {
            s_resync_wanted = 0;
            s_resync_at = GetTickCount();
            psx_modrb_disable();
            say("the games differ: sending the host's game again (frame %u)", s_frame);
            s_state = ST_SAVE;
        } else if (s_state_in && s_role == ROLE_JOIN) {
            s_state_in = 0;
            psx_modrb_disable();
            s_join_loading = 0;
            say("the host sends its game again (frame %u)", s_frame);
            s_state = ST_LOAD;
        }
        if (!later) s_resync_wanted = 0;
    }
    switch (s_state) {
    case ST_WAIT:
        try_connect();
        return;
    case ST_PING: {   /* host: how far away is the other player? */
        if (!net_poll()) return;   /* what arrived first (the other PC's reason, when it leaves) */
        if (s_pings_sent < PINGS) {
            uint32_t i = (uint32_t)s_pings_sent;
            s_ping_sent[i] = GetTickCount();
            send_msg_all(MSG_PING, &i, 4);
            s_pings_sent++;
            return;
        }
        DWORD rtt_max = 0;
        for (int i = 0; i < s_npeers; ++i) {
            if (s_peer[i].pongs < PINGS) {
                if (GetTickCount() - s_ping_sent[0] > 10000) close_all(1, "the other player does not answer");
                return;
            }
            if (s_peer[i].rtt_max > rtt_max) rtt_max = s_peer[i].rtt_max;
        }
        if (!main_menu_shown()) return;
        if (!s_delay_fixed) {
            int d = (int)((rtt_max / 2 + FRAME_MS - 1) / FRAME_MS) + 2;
            s_delay = d < MIN_DELAY ? MIN_DELAY : d > MAX_DELAY ? MAX_DELAY : d;
        }
        s_ping_delay = s_delay;
        uint32_t d = (uint32_t)s_delay;
        send_msg_all(MSG_DELAY, &d, 4);
        say("ping %u ms: buttons %u frames late", (unsigned)rtt_max, d);
        s_state = ST_SAVE;
        return;
    }
    case ST_SAVE:   /* host: the state the game continues from on both PCs */
        if (!psx_mod_state_save(STATE_SLOT)) { close_all(1, "could not save the state"); return; }
        s_state = ST_SEND;
        neutral(&pads[0]); neutral(&pads[1]);   /* this frame belongs to no one */
        return;
    case ST_SEND: {
        if (psx_mod_state_pending()) { neutral(&pads[0]); neutral(&pads[1]); return; }
        uint8_t* data = NULL;
        size_t size = 0;
        if (!psx_mod_state_read(STATE_SLOT, &data, &size)) { close_all(1, "could not read the state"); return; }
        /* the message: the plugins' own state (its size, then packed), then
         * the console's (already packed) */
        const uint32_t own = host_state_size();
        const uint8_t* raw = s_start_state;           /* state_hook's */
        uLongf packed = compressBound(own);
        uint8_t* m = malloc(8u + packed + size);
        int ok = m != NULL && raw != NULL;
        if (ok) {
            ok = compress2(m + 8, &packed, raw, own, 1) == Z_OK;
        }
        if (ok) {
            const uint32_t pk = (uint32_t)packed;
            memcpy(m, &own, 4);
            memcpy(m + 4, &pk, 4);
            memcpy(m + 8u + pk, data, size);
            s_in_total = (uint32_t)(8u + pk + size);
            ok = send_msg_all(MSG_STATE, m, s_in_total);
        }
        free(m);
        if (!ok) { free(data); close_all(1, "could not send the state"); return; }
        s_epoch++;   /* the buttons after this state are the new start's */
        say("state queued (%u + %u bytes)", (unsigned)size, (unsigned)packed);
        s_send_data = data;
        s_send_size = size;
        s_send_start = GetTickCount();
        s_state = ST_DRAIN;
        neutral(&pads[0]); neutral(&pads[1]);
        return;
    }
    case ST_DRAIN: {   /* host: the game goes on while the network takes the state */
        neutral(&pads[0]); neutral(&pads[1]);
        if (!net_poll()) { free(s_send_data); s_send_data = NULL; return; }
        if (tx_pending()) {
            if (GetTickCount() - s_send_start > 120000) {
                free(s_send_data); s_send_data = NULL;
                close_all(1, "the other player does not take the state");
            }
            return;
        }
        /* The host loads the state it sent, as the other PC does: what a
         * state does not hold (the disc's and the sound chip's progress
         * inside their current work) then restarts the same on both. */
        const int loaded = psx_mod_state_load(s_send_data, s_send_size);
        free(s_send_data); s_send_data = NULL;
        if (!loaded) { close_all(1, "could not reload the state"); return; }
        say("state sent in %u ms", (unsigned)(GetTickCount() - s_send_start));
        s_state = ST_RELOAD;
        return;
    }
    case ST_RELOAD:   /* host: its own load of the state sent */
        if (psx_mod_state_pending()) return;
        s_rb_refused = 0;
        say("state reloaded, playing (buttons %d frames late)", s_delay);
        s_state = ST_PLAY;
        s_frame = 0;
        break;   /* the first frame after the load: lockstep frame 0, as on the other PC */
    case ST_LOAD: {   /* join: wait for the host's start and state, load it */
        if (s_join_loading) {
            if (psx_mod_state_pending()) return;
            s_join_loading = 0;
            s_state = ST_PLAY;
            s_frame = 0;
            s_rb_refused = 0;
            say("state loaded, playing (buttons %d frames late)", s_delay);
            break;   /* the first frame after the load: lockstep frame 0 */
        }
        if (!net_poll()) return;   /* hello, settings, the start, pings, the delay */
        Peer* h = &s_peer[0];
        uint32_t type, len, own = 0, pk = 0;
        uint8_t* body;
        if (!message(h, &type, &body, &len) || type != MSG_STATE) return;
        if (len > 8) { memcpy(&own, body, 4); memcpy(&pk, body + 4, 4); }
        if (len <= 8 || own != host_state_size() || pk >= len - 8u) { close_all(1, "the other player has a different version of the mod"); return; }
        uint8_t* raw = malloc(own);
        uLongf got = own;
        if (!raw || uncompress(raw, &got, body + 8, pk) != Z_OK || got != own) { free(raw); close_all(1, "the host's state is damaged"); return; }
        if (!psx_mod_state_load(body + 8u + pk, len - 8u - pk)) { free(raw); close_all(1, "could not load the state"); return; }
        free(s_start_state);
        s_start_state = raw;                          /* put with the console's */
        s_epoch++;
        s_join_loading = 1;
        message_done(h, len);
        return;
    }
    case ST_PLAY:
        break;
    default:
        return;
    }
    if (s_frame == 0 && !psx_modrb_resimulating()) { s_ui = UI_IDLE; s_mu.page = 0; }

    /* lockstep: send this player's buttons for frame + delay, play frame
     * with every player's buttons of frame (neutral before the delay) */
    if (s_frame == 0 && !(s_rb && psx_modrb_enabled())) {
        if (s_rb) {
            const int want = s_ping_delay - 1, least = want < 2 ? 2 : want > 4 ? 4 : want;
            /* (the host's game sent again in the same session: what this PC learnt stays. Back at the
             * least, everybody guessed and played frames again for half a minute) */
            if (!s_local_learnt || s_rb_local < least) s_rb_local = least;
            if (getenv("TJ_ONLINE_LOCAL")) s_rb_local = atoi(getenv("TJ_ONLINE_LOCAL"));      /* test: from so many */
            s_local_learnt = 1;
            s_delay = s_rb_local;
        }
        memset(s_have, 0, sizeof s_have);
        memset(s_newest, 0, sizeof s_newest);
        for (int s = 0; s < MAX_PLAYERS; ++s)
            for (int i = 0; i < s_delay; i++) {   /* the first frames: nobody presses */
                neutral(&s_pad[s][i % RING]);
                s_have[s][i % RING] = (uint32_t)i + 1;
                s_at[s][i % RING] = 0;
                s_newest[s] = (uint32_t)s_delay;
            }
        for (int s = 0; s < MAX_PLAYERS; ++s) if (s_gone[s]) s_gone[s] = 1u;
        s_last_sent = (uint32_t)s_delay - 1u;
        s_send_delay = s_delay;
        s_delay_drop_at = GetTickCount() + 3000;
    }
    if (s_rb) { rb_step(pads, mine); return; }
    /* this player's buttons for the frames up to frame + delay not sent yet
     * (the delay grew: the frames in between get the same buttons; it
     * shrank: nothing new until frame + delay passes what was sent). Each
     * frame's buttons are fixed once sent, so every PC plays the same. */
    {
        const double t = now_ms();
        if (s_prev_exit > 0.0 && s_frame > 1) {
            const double w = t - s_prev_exit;
            s_work_sum += w; s_work_n++;
            if (w > s_work_max) s_work_max = w;
            if (w > 18.0) s_work_over18++;
            if (w > 21.0) s_work_over21++;
        }
    }
    /* every frame, not only when waiting: with the buttons on time over UDP
     * the checksums and a leaving PC (TCP) would never be seen */
    if (!net_poll()) return;
    adapt_delay();
    const uint32_t ahead = s_frame + (uint32_t)s_send_delay;
    while ((int32_t)(ahead - s_last_sent) > 0) {
        s_last_sent++;
        local_store(s_last_sent, &mine);
        PadMsg m = { s_last_sent, PAD_TAG(s_slot), mine };
        if (!send_msg_all(MSG_PAD, &m, sizeof m)) { close_all(1, "the connection broke"); return; }
    }
    udp_send();
    const DWORD wait_start = GetTickCount();
    if (!wait_remote(s_frame)) return;
    {
        const uint32_t w = GetTickCount() - wait_start;
        if (w >= 2) {
            /* waited: another PC's packets were lost or late -- ask (in ours)
             * for a frame further ahead for a while */
            if (s_loss_bonus < 4) s_loss_bonus++;
            s_loss_bonus_drop_at = GetTickCount() + 5000;
            s_stat_waits++;
            s_stat_wait_ms += w;
            if (w > s_stat_wait_max) s_stat_wait_max = w;
        }
        stats_tick();
        s_prev_exit = now_ms();
    }
    {
        PSXModPad all[MAX_PLAYERS];
        for (int s = 0; s < MAX_PLAYERS; ++s) {
            if (s < s_slots) all[s] = s_pad[s][s_frame % RING];
            else neutral(&all[s]);
        }
        frame_pads(pads, all, s_frame);
    }

    if (s_frame && s_frame % CHECK_EVERY == 0) {   /* a check starts */
        s_crc = 0xFFFFFFFFu;
        s_crc_next = 0x80010000u;   /* above the BIOS kernel */
        s_crc_frame = s_frame;
        if (env_on("TJ_ONLINE_DUMP")) {   /* test: the RAM of each check, to compare */
            char path[96];
            static int s_dumps;
            snprintf(path, sizeof path, "online_ram_p%d_%02d_%u.bin", s_slot + 1, s_dumps++, s_frame);
            FILE* f = fopen(path, "wb");
            if (f) {
                for (uint32_t a = 0x80000000u, top = CHECK_END; a < top; a += 4) {
                    uint32_t w = psx_mod_read_word(a);
                    fwrite(&w, 4, 1, f);
                }
                fclose(f);
            }
        }
    }
    if (s_crc_next) {
        ram_checksum_part();
        if (!s_crc_next) {   /* the last part: compare */
            s_check_frame = s_crc_frame;
            s_check_mine = ~s_crc;
            s_check_mine_ok = 1;
            uint32_t body[2] = { s_crc_frame, s_check_mine };
            send_msg_all(MSG_CHECK, body, sizeof body);
            for (int k = 0; k < s_npeers; ++k) check_compare(&s_peer[k]);
            if ((s_crc_frame / CHECK_EVERY) % 10 == 0) say("frame %u in step", s_crc_frame);
        }
    }
    s_frame++;
    test_ko();
    test_arm(); test_rubbish(); test_say();
    test_split();
}
#endif

/* ---- the room search (the join window's thread) -------------------------- */

#if defined(_WIN32)
static SOCKET s_search = INVALID_SOCKET;
static struct { TjOnlineRoom room; DWORD seen; } s_rooms[16];
static int s_room_count;
static uint32_t s_search_game;
#endif

int tj_online_search_start(void) {
#if defined(_WIN32)
    if (s_search != INVALID_SOCKET) return 1;
    if (!net_ready()) return 0;
    s_search = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_search == INVALID_SOCKET) return 0;
    BOOL on = TRUE;
    setsockopt(s_search, SOL_SOCKET, SO_REUSEADDR, (const char*)&on, sizeof on);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(TJ_ONLINE_PORT + 1);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s_search, (struct sockaddr*)&a, sizeof a) != 0) { close_sock(&s_search); return 0; }
    u_long nb = 1;
    ioctlsocket(s_search, FIONBIO, &nb);
    s_room_count = 0;
    s_search_game = game_code_hash();
    return 1;
#else
    return 0;
#endif
}

int tj_online_search_poll(TjOnlineRoom* rooms, int max) {
#if defined(_WIN32)
    if (s_search == INVALID_SOCKET) return 0;
    for (;;) {
        Beacon b;
        struct sockaddr_in from;
        int fl = sizeof from;
        int n = recvfrom(s_search, (char*)&b, sizeof b, 0, (struct sockaddr*)&from, &fl);
        if (n == SOCKET_ERROR) break;
        if (n != (int)sizeof b || b.magic != BEACON_MAGIC || b.version != VERSION || b.game != s_search_game) continue;
        char addr[64];
        inet_ntop(AF_INET, &from.sin_addr, addr, sizeof addr);
        b.name[sizeof b.name - 1] = 0;
        /* one room per host: the same beacon reaches this PC on several networks */
        int i;
        for (i = 0; i < s_room_count; i++)
            if (!strcmp(s_rooms[i].room.name, b.name) && s_rooms[i].room.port == (int)b.port) break;
        if (i == s_room_count) {
            if (s_room_count == 16) continue;
            s_room_count++;
            snprintf(s_rooms[i].room.addr, sizeof s_rooms[i].room.addr, "%s", addr);
        }
        s_rooms[i].room.port = (int)b.port;
        snprintf(s_rooms[i].room.name, sizeof s_rooms[i].room.name, "%s", b.name);
        s_rooms[i].seen = GetTickCount();
    }
    /* a host announces itself every second: gone after a few silent ones */
    for (int i = 0; i < s_room_count;)
        if (GetTickCount() - s_rooms[i].seen > 3500) s_rooms[i] = s_rooms[--s_room_count];
        else i++;
    int n = 0;
    for (int i = 0; i < s_room_count && n < max; i++) rooms[n++] = s_rooms[i].room;
    return n;
#else
    (void)rooms; (void)max;
    return 0;
#endif
}

void tj_online_search_stop(void) {
#if defined(_WIN32)
    close_sock(&s_search);
    s_room_count = 0;
#endif
}

#if defined(_WIN32)
/* ---- the opponent's view -------------------------------------------------- */
/* A match draws two views, one above the other, each with its own drawing
 * area: rows 10-118 and 119-228 of buffers 240 lines apart. */
static const int k_view_rows[2][3] = { {10, 118, 10}, {119, 228, 120} };   /* (first, last, its line 0) */
#define VIEW_LINE0  65              /* where the line 0 of the only view shown goes: the middle */
static int s_view_drawn = -1;        /* the view of the list the GPU has: a picture or two after s_view */
static void view_show(int view) {
    s_view_drawn = view;
    if (view < 0) {
        psx_mod_set_hidden_area(-1, -1);
        psx_mod_set_hidden_line(-1);
        psx_mod_set_area_remap(-1, -1, -1, -1, 0);
        return;
    }
    const int row = g_tj_four.n > 2 ? view >> 1 : view & 1;
    const int *own = k_view_rows[row], *other = k_view_rows[row ^ 1];
    psx_mod_set_area_pitch(240);
    psx_mod_set_hidden_area(other[0], other[1]);
    psx_mod_set_hidden_line(119);   /* the line between the views (with the countdown's letters) */
    psx_mod_set_area_remap(own[0], own[1], own[0] + VIEW_LINE0 - own[2], own[1] + VIEW_LINE0 - own[2], VIEW_LINE0 - own[2]);
}

static void view_session(int on) { view_show(on ? s_view : -1); }

/* The other player's health (portrait and bar, drawn in its hidden view; x
 * in the game's 512-wide HUD):
 * shown in the own view, as low again as the HUD is high, under it. -> the
 * lines to move it, or 0 when nothing is to be shown. */
#define OTHER_HUD_DROP 44
int tj_online_other_hud_dy(int x) {
    if (s_view < 0 || !in_match() || tj_players() > 2) return 0;   /* (more than two: tomjerry_over.c) */
    /* only the portrait's side (Jerry's on the left, Tom's on the right): not
     * what the other holds, nor its button prompts */
    if (((s_view ^ 1) & 1) ? x < 256 : x >= 256) return 0;
    return VIEW_LINE0 - k_view_rows[(s_view ^ 1) & 1][2] + OTHER_HUD_DROP;
}

void tj_online_close_centre(struct CPUState* cpu) {
    if (s_view < 0) return;
    const uint32_t at = cpu->gpr[29] + 16u;
    if (g_tj_four.n > 2) { cpu->gpr[7] = 256u; psx_mod_write_word(at, 120u); return; }
    const uint32_t own = psx_mod_read_word(0x8006CA20u + 4u * (uint32_t)(s_view & 1));
    const int x = (int16_t)psx_mod_read_half(own + 308u), y = (int16_t)psx_mod_read_half(own + 310u);
    if ((int)cpu->gpr[7] == x && (int)psx_mod_read_word(at) == y)      /* on the own character */
        psx_mod_write_word(at, (uint32_t)(y + VIEW_LINE0 - k_view_rows[s_view][2]));
    else {
        cpu->gpr[7] = 256u;
        psx_mod_write_word(at, 120u);
    }
}

/* WIN! and LOSE! are drawn over the whole picture, each at the height of its
 * player's view: show the own one, where the own view is now. */
#define FN_BANNER   0x80049020u     /* (x, y, word, ..., 28(sp) kind: 1 the result) */
int g_tj_word_view = -1;     /* whose word it is, for tomjerry_four.c: the height is this PC's own from here on */
static int banner_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (s_view < 0 || tj_players() > 2 || psx_mod_read_word(FN_BANNER) != 0x27BDFFC8u || psx_mod_read_word(cpu->gpr[29] + 28u) != 1u) return 0;
    const int of = (int)cpu->gpr[5] >= 120;      /* y 40: the first's, 150: the second's */
    g_tj_word_view = of;
    cpu->gpr[5] = of == (s_view & 1) ? cpu->gpr[5] + (uint32_t)(VIEW_LINE0 - k_view_rows[of][2]) : 400u;
    return 0;
}

static void online_activate(void) {
    static int s_active;
    if (s_active) return;
    s_active = 1;
    {   /* (as Toy Story Racer) the console's waits a PC has no need of, the
         * same on every PC: the draw lists taken at once (dma_gpu_ll.c), so
         * the game no longer polls the GPU while the console would be sending
         * them; the controller's bytes in a few cycles (sio.c), so its pad
         * routine no longer reads the port's status thousands of times a
         * frame. TJ_LLINSTANT=0 / TJ_SIOFAST=0: the console's timing (tests) */
        extern int g_dma_gpu_ll_instant;
        extern uint32_t g_sio_baud_cycles, g_sio_ack_cycles;
        const char* q = getenv("TJ_LLINSTANT");
        g_dma_gpu_ll_instant = !(q && q[0] == '0');
        q = getenv("TJ_SIOFAST");
        const unsigned div = q && q[0] ? (unsigned)atoi(q) : 1u;   /* 8 (as Toy Story Racer) loses the pad here; 2-4 gain nothing measurable */
        if (div > 1u) { g_sio_baud_cycles = 1088u / div; g_sio_ack_cycles = 170u / div; }
    }
    fprintf(stdout, "TOMJERRY ONLINE PLAY ACTIVATED\n");
    fflush(stdout);
    psx_mod_set_pad_hook(online_pads);
    if (env_on("TJ_HIDE_TEST")) { s_view = atoi(getenv("TJ_HIDE_TEST")); view_session(1); }   /* test: the view alone, offline */
    /* tests: started by the environment */
    const char* v;
    const char* role = getenv("TJ_ONLINE");
    if (!role || !role[0]) return;
    int port = TJ_ONLINE_PORT;
    if ((v = getenv("TJ_ONLINE_PORT")) && atoi(v) > 0) port = atoi(v);
    s_autostart = (v = getenv("TJ_ONLINE_PLAYERS")) && atoi(v) > 1 ? atoi(v) : 2;
    if ((v = getenv("TJ_ONLINE_NAME")) && v[0]) s_test_name = v;
    if (!strcmp(role, "host")) tj_online_host(port);
    else if (!strcmp(role, "join")) tj_online_join((v = getenv("TJ_ONLINE_ADDR")) && v[0] ? v : "127.0.0.1", port);
}

int tj_online_playing(void) { return s_state == ST_PLAY; }
/* is it this PC's player who has pressed one of these, of the buttons the game sees now? */
int tj_online_own_pressed(uint32_t mask) {
    int own = 0;
    for (uint32_t k = 1; k < 10u && k <= s_frame; ++k)
        own |= s_have[s_slot][(s_frame - k) % RING] == s_frame - k + 1u && (~s_pad[s_slot][(s_frame - k) % RING].buttons & mask);
    return own && !psx_modrb_resimulating();
}
int tj_online_players(void) { return s_slots; }
/* what is there to see of a session's start; the percentages are -1 where this PC cannot know */
int tj_start_still(void) { return s_state == ST_PLAY && s_in.on == 1 && s_in.still; }
int tj_start_shown(TjReady* o) {
    memset(o, 0, sizeof *o);
    if (in_match() || !session_on()) { s_in_here = 0; return 0; }
    for (int i = 0; i < 4; ++i) o->percent[i] = -1;
    const int host = s_role == ROLE_HOST, own = me();
    if (s_state == ST_PLAY) {
        if (s_in.on != 1) return 0;
        for (int i = 0; i < s_slots; ++i)
            for (uint32_t k = 0; k < RING; ++k) if (s_have[i][k]) { s_in_here |= 1 << i; break; }
        s_in_here |= 1 << own;
        o->all = in_settled();
        for (int i = 0; i < s_slots; ++i) {
            o->percent[i] = s_in_here >> i & 1 && (o->all || i == own) ? 100 : 99;
            if (o->percent[i] < 100 && !tj_online_lost(i)) o->all = 0;
        }
        return 1;
    }
    s_in_here = 0;
    if (s_epoch > 1u) return 0;
    if (host) {
        if (s_state != ST_SAVE && s_state != ST_SEND && s_state != ST_DRAIN && s_state != ST_RELOAD) return 0;
        o->percent[own] = 100;
        for (int i = 0; i < s_npeers; ++i) {
            const Peer* p = &s_peer[i];
            const double left = (double)(p->tx_len - p->tx_off), all = s_in_total ? (double)s_in_total : 1.0;
            const int got = s_state == ST_RELOAD ? 99 : s_state != ST_DRAIN ? 0 : (int)(99.0 * (1.0 - left / all));
            if (p->slot > 0 && p->slot < 4) o->percent[p->slot] = got < 0 ? 0 : got > 99 ? 99 : got;
        }
        return 1;
    }
    if (s_state != ST_LOAD) return 0;
    const Peer* h = &s_peer[0];
    uint32_t type = 0, len = 0;
    if (h->rx_len >= 8u) { memcpy(&type, h->rx, 4); memcpy(&len, h->rx + 4, 4); }
    if (!s_join_loading && type != MSG_STATE) return 0;       /* still in the room */
    o->percent[0] = 100;
    o->percent[own] = s_join_loading ? 99 : (int)(99.0 * (double)(h->rx_len - 8u) / (len ? (double)len : 1.0));
    if (o->percent[own] > 99) o->percent[own] = 99;
    return 1;
}
int tj_online_cast(void) { return s_cast_same; }
int tj_online_session(void) { return s_state == ST_PLAY || s_state == ST_RELOAD || (s_state == ST_LOAD && s_join_loading); }
int tj_online_slot(void) { return me(); }
int tj_online_view(void) { return s_view; }
int tj_online_split(void) { return s_view < 0; }
int tj_online_own(void) { return session_on() ? me() : -1; }
void tj_online_picture(void) { if (s_view >= 0 && s_view_next >= 0 && session_on() && in_match() && g_tj_four.n > 2) s_view = s_view_next; }
void tj_online_list_view(int view) { if (view != s_view_drawn) view_show(view); }
void tj_online_whole_picture(int on) {
    static int was = -1;
    if (on) { was = s_view_drawn; view_show(-1); } else view_show(was);
}
int tj_online_page(void) { return s_ui != UI_IDLE || s_mu.page; }
int tj_online_lost(int player) { return s_state == ST_PLAY && s_lost.mask >> player & 1; }
int tj_online_pad(int player, PSXModPad* out) {
    if (!session_on() || player < 2 || player > 3) return 0;
    if (s_state == ST_PLAY) *out = s_extra[player - 2]; else neutral(out);
    return 1;
}
void tj_online_name(int player, char* out, size_t cap) {
    out[0] = 0;
    if (player < s_order.n) tj_game_letters(out, cap, s_names[s_order.slot[player] & 3]);
    if (!out[0]) snprintf(out, cap, "%d", player + 1);
}

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_online_plugin) {
    tj_state_add_local(&s_view, sizeof s_view, NULL, NULL);      /* (tomjerry_watch.c) */
    psx_mod_option_live(PACKAGE, "online", "resync");
    InitializeCriticalSection(&s_req_lock);
    const char* v;
    if ((v = getenv("TJ_ONLINE_DELAY")) && v[0] && atoi(v) >= 0 && atoi(v) <= MAX_DELAY) {
        s_delay = atoi(v);
        s_delay_fixed = 1;
    }
    (void)psx_mod_register_activation_plugin("tomjerry.online", online_activate);
    tj_state_add_more(&s_mu, sizeof s_mu);
    tj_state_add_more(&s_order, sizeof s_order);
    tj_state_add_more(&s_in, sizeof s_in);
    tj_state_add_more(&s_lost, sizeof s_lost);
    tj_state_add_more(s_extra, sizeof s_extra);
    psx_mod_set_state_hook(state_hook);
    psx_mod_set_state_site(state_site);
    (void)psx_mod_register_function_filter_plugin("tomjerry.online", FN_TEXT, text_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.online", FN_BANNER, banner_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.online", FN_MOVE, move_filter);
    tj_state_add_more(&s_menu, sizeof s_menu);
    (void)psx_mod_register_function_filter_plugin("tomjerry.online", FN_ACTION, action_filter);
}
#else
int g_tj_word_view = -1;
int tj_online_playing(void) { return 0; }
int tj_online_own_pressed(uint32_t mask) { (void)mask; return 0; }
int tj_online_players(void) { return 2; }
int tj_start_shown(TjReady* o) { (void)o; return 0; }
int tj_start_still(void) { return 0; }
int tj_online_cast(void) { return 0; }
int tj_online_session(void) { return 0; }
int tj_online_slot(void) { return 0; }
int tj_online_view(void) { return -1; }
int tj_online_split(void) { return 1; }
int tj_online_own(void) { return -1; }
void tj_online_whole_picture(int on) { (void)on; }
void tj_online_list_view(int view) { (void)view; }
void tj_online_picture(void) {}
int tj_online_page(void) { return 0; }
int tj_online_lost(int player) { (void)player; return 0; }
int tj_online_pad(int player, PSXModPad* out) { (void)player; (void)out; return 0; }
void tj_online_name(int player, char* out, size_t cap) { (void)player; (void)cap; out[0] = 0; }
#endif

