#include <stdarg.h>
#include "psx_modrb.h"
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
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#endif

/* Tom and Jerry in House Trap - two players online (ported from the Toy Story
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

#define STATE_SLOT     11            /* the save state slot used for the start */
#define MIN_DELAY      2
#define MAX_DELAY      16
#define RING           64            /* frames of buttons kept */
#define CHECK_EVERY    120           /* frames between RAM checksums */
#define PINGS          8             /* round trips measured before the start */
#define FRAME_MS       17            /* a frame, rounded up (60 Hz; 50 Hz is slower) */
#define CONNECT_MS     15000         /* join: give up when the host does not answer */
#define MAGIC          0x4F4A4D54u   /* "TMJO" */
#define BEACON_MAGIC   0x424A4D54u   /* "TMJB" */
#define VERSION        1u

enum { ROLE_NONE, ROLE_HOST, ROLE_JOIN };
enum { ST_OFF, ST_WAIT, ST_PING, ST_SAVE, ST_SEND, ST_RELOAD, ST_LOAD, ST_PLAY, ST_DEAD };
enum { MSG_HELLO = 1, MSG_STATE = 2, MSG_PAD = 3, MSG_CHECK = 4,
       MSG_PING = 5, MSG_PONG = 6, MSG_DELAY = 7, MSG_SETTINGS = 8, MSG_MARGIN = 9,
       MSG_SESSION = 10 };

/* (The session code takes any number of players, the host in the middle: the
 * game has two.) */
#define MAX_PLAYERS    2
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
#if defined(_WIN32)
typedef struct {                    /* another PC (the host's: those who joined; theirs: the host) */
    SOCKET sock;
    uint32_t ip;                    /* its address (network order) */
    uint8_t* rx;                    /* receive buffer */
    size_t rx_len, rx_cap;
    int slot;                       /* its player */
    int ready;                      /* hello and settings checked */
    struct sockaddr_in udp;         /* where its UDP comes from (host: learned) */
    int udp_ok;
    uint32_t peer_ms, peer_ms_at;   /* its last send time, and when it came */
    int bonus;                      /* lockstep: frames more it asks for */
    float ahead;                    /* rollback: frames it runs past its confirmed ones */
    int pongs;
    DWORD rtt_max;
    uint32_t rbc[8], rbc_f[8];      /* rollback: its checksums */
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
#define RB_LOCAL_DELAY 1    /* frames this PC's own buttons are late (so most arrive in time) */
static int s_rb;                       /* rollback play is on */
static uint32_t s_rb_confirmed;        /* the frames below were played with the real buttons */
static PSXModPad s_used[MAX_PLAYERS][RING];   /* the buttons each frame was played with */
static uint32_t s_used_tag[RING];      /* frame + 1 */
static PSXModPad s_last[MAX_PLAYERS];  /* the newest real buttons known (the guess) */
static uint32_t s_last_frame[MAX_PLAYERS];
static uint32_t s_rb_rollbacks, s_rb_deepest, s_rb_stalls, s_rb_guessed, s_rb_slowed;
static float s_rb_ahead_avg;           /* frames past the confirmed ones, here */
static uint32_t s_rbc_mine[8], s_rbc_mine_f[8], s_rbc_sent;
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
static int s_hide;                  /* each player sees their own view only (the host's choice) */
static int s_hide_choice = -1;      /* chosen in the menu; -1: the launcher's option */
#define MATCH_CODE_AT 0x8003D64Cu       /* GAME.OVL, the match loop: there when a match is on */
#define MATCH_CODE    0x0C00F66Du
#define MENU_CODE_AT  0x80041680u       /* FRONTEND.OVL over it (the loop's code stays in memory below) */
#define MENU_CODE     0x0C012865u
static int in_match(void) {
    return psx_mod_read_word(MATCH_CODE_AT) == MATCH_CODE && psx_mod_read_word(MENU_CODE_AT) != MENU_CODE;
}
static const uint32_t k_skip[][2] = { {0x8003BD20u, 4u}, {0, 0} };   /* {address, bytes}: the Psy-Q VSync's last line counter (a replay takes other time) */
static int hide_wanted(void);
float g_tj_cam_xs;                  /* the x scale the camera's limits use, agreed; 0: the display's */
static void view_session(int on);
static int in_match(void);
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
    case ST_PING: case ST_SAVE: case ST_SEND: case ST_RELOAD: case ST_LOAD: return TJ_ONLINE_STARTING;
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
    return h;
}

#if defined(_WIN32)
static void close_sock(SOCKET* s) {
    if (*s != INVALID_SOCKET) closesocket(*s);
    *s = INVALID_SOCKET;
}

static void peer_close(Peer* p) {
    close_sock(&p->sock);
    p->rx_len = 0;
    p->udp_ok = 0;
    p->ready = 0;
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
    psx_mod_set_widescreen_x_margin(-1);   /* this PC's own again */
    s_failed = failed;
    s_state = ST_DEAD;
    s_view_left = s_view >= 0 && in_match();
    if (!s_view_left) s_view = -1;
    s_join_loading = 0;
    s_slot = 0;
    s_slots = 2;
    g_tj_cam_xs = 0.0f;
    if (!s_view_left) view_session(0);
    {   /* this PC alone again */
        extern int g_psx_mod_lockstep, g_cdrom_savestate_boost_off;
        g_psx_mod_lockstep = 0;
        g_cdrom_savestate_boost_off = 0;
    }
    if (was_on || failed) say("%s (frame %u)", why, s_frame);
}

static int send_all(Peer* p, const void* data, size_t len) {
    const char* c = (const char*)data;
    while (len) {
        int n = send(p->sock, c, (int)(len > 65536 ? 65536 : len), 0);
        if (n == SOCKET_ERROR) {
            if (WSAGetLastError() == WSAEWOULDBLOCK) { Sleep(0); continue; }
            return 0;
        }
        c += n; len -= (size_t)n;
    }
    return 1;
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
        if (dot && (!_stricmp(dot, ".png") || !_stricmp(dot, ".bak") || !_stricmp(dot, ".obj") || !_stricmp(dot, ".mtl"))) continue;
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

#define SETTINGS_CAP 640
static void game_settings(char* out, size_t cap) {
    static const struct { const char* label; const char* id; } feats[] = {
        { "WIDESCREEN", "widescreen" }, { "60 FPS", "sixty-fps" }, { "NATIVE RENDERER", "native-renderer" },
        { "INSTANT LOADING", "instant-loading" }, { "LEVEL TEXTS", "level-text" }, { "ALLROOMS", "allrooms" },
        { "OPEN HOUSE", "open-house" }, { "RANDOM ITEMS", "random-items" }, { "UNLOCK LEVELS", "unlock-levels" },
        { "PAUSE MENU", "pause-menu" }, { "BIG MEMORY", "big-memory" }, { "ITALIAN TEXT", "italian-text-fix" },
        { "NO CREDITS", "skip-credits" },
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
    if (n < cap) snprintf(out + n, cap - n, "FRAME RATE=%s;ROLLBACK=%d;RENDERER=%d;LEVEL FILES=%08X;", v, rb_wanted(), psx_mod_native_supported(), files);
}

/* this display's shape: what the game's on-screen tests and the camera's
 * limits (tomjerry_native.c) depend on */
static int32_t s_shape[2];
static void own_shape(int32_t m[2]) {
    m[0] = psx_mod_widescreen_own_x_margin();
    m[1] = (int32_t)(psx_mod_gte_x_ratio() * 65536.0f);
    memcpy(s_shape, m, sizeof s_shape);
}
/* all use the widest one's */
static void use_shape(int32_t margin, int32_t ratio) {
    if (margin > s_shape[0] && margin <= 4096) s_shape[0] = margin;
    if (ratio > 6553 && ratio < s_shape[1]) s_shape[1] = ratio;
    psx_mod_set_widescreen_x_margin(s_shape[0]);
    g_tj_cam_xs = (float)s_shape[1] / 65536.0f;
}

/* a connection is up: say hello, with this PC's settings */
static void peer_open(Peer* p, SOCKET sock) {
    memset(&p->udp, 0, sizeof p->udp);
    p->sock = sock;
    nonblocking(sock);
    p->rx_len = 0;
    p->ready = 0;
    p->udp_ok = 0;
    p->ip = 0;
    {
        struct sockaddr_in a;
        int len = sizeof a;
        if (getpeername(sock, (struct sockaddr*)&a, &len) == 0) { p->ip = a.sin_addr.s_addr; p->udp = a; }
    }
    s_game = game_code_hash();
    uint32_t hello[3] = { MAGIC, VERSION, s_game };
    send_msg(p, MSG_HELLO, hello, sizeof hello);
    char settings[SETTINGS_CAP];
    game_settings(settings, sizeof settings);
    send_msg(p, MSG_SETTINGS, settings, (uint32_t)strlen(settings) + 1u);
    {   /* this PC's widescreen margin: all use the largest (see MSG_MARGIN) */
        int32_t m[2];
        own_shape(m);
        send_msg(p, MSG_MARGIN, m, sizeof m);
    }
}

/* the session's per-game values, before the first frame */
static void session_reset(void) {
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
        memset(p->rbc_f, 0, sizeof p->rbc_f);
    }
}

/* the players this session has, and this PC's */
static void session_players(int slots, int slot) {
    s_slots = slots;
    s_slot = slot;
    s_view = s_hide ? slot : -1;
    view_session(s_hide);
}

static int hide_wanted(void) {
    char v[16];
    if (env_on("TJ_ONLINE_HIDE")) return 1;   /* test */
    if (s_hide_choice >= 0) return s_hide_choice;
    return psx_mod_option_value(PACKAGE, "online", "opponent_view", v, sizeof v) && strcmp(v, "hidden") == 0;
}

/* host: the players here are the session's; tell each its player */
static void session_begin(void) {
    close_sock(&s_listen);
    close_sock(&s_beacon);
    session_reset();
    s_hide = hide_wanted();
    for (int i = 0; i < s_npeers; ++i) {
        uint32_t body[3] = { (uint32_t)(i + 1), (uint32_t)(s_npeers + 1), (uint32_t)s_hide };
        s_peer[i].slot = i + 1;
        send_msg(&s_peer[i], MSG_SESSION, body, sizeof body);
        send_msg(&s_peer[i], MSG_MARGIN, s_shape, sizeof s_shape);
    }
    session_players(s_npeers + 1, 0);
    s_state = ST_PING;
    say("%d players: starting", s_slots);
}

static void peer_drop(int i, const char* why) {
    say("a player was not let in: %s", why);
    peer_close(&s_peer[i]);
    Peer t = s_peer[i];   /* keeps its buffer */
    for (int k = i; k + 1 < s_npeers; ++k) s_peer[k] = s_peer[k + 1];
    s_peer[s_npeers - 1] = t;
    s_npeers--;
}

static const char* handle_message(Peer* p, uint32_t type, const uint8_t* body, uint32_t len);
static int main_menu_shown(void);

/* host: take the players who come, until the start */
static void host_wait(void) {
    beacon_tick();
    if (s_npeers < MAX_PEERS) {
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
        const int alive = pump(p);
        const char* bad = NULL;
        uint32_t type, len;
        uint8_t* body;
        while (!bad && message(p, &type, &body, &len)) {
            bad = handle_message(p, type, body, len);
            message_done(p, len);
        }
        if (bad || !alive) { peer_drop(i, bad ? bad : "left"); --i; continue; }
    }
    int ready = 0;
    for (int i = 0; i < s_npeers; ++i) ready += s_peer[i].ready;
    if (!s_npeers || ready != s_npeers) return;
    /* only from the main menu: both go on from there */
    if (!main_menu_shown()) return;
    if (s_npeers + 1 >= MAX_PLAYERS) {
        session_begin();
    }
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
static struct { uint32_t lo, hi; } s_skip[40];
static int s_nskip;
static void skip(uint32_t lo, uint32_t n) {
    if (lo >= 0x80010000u && lo < 0x80800000u && n && s_nskip < 40) { s_skip[s_nskip].lo = lo & ~3u; s_skip[s_nskip++].hi = lo + n; }
}
/* test: Tom loses at this frame, on both PCs alike */
static void test_ko(void) {
    static int at = -1;
    if (at < 0) { const char* v = getenv("TJ_ONLINE_KO"); at = v ? atoi(v) : 0; }
    if (at > 0 && s_frame == (uint32_t)at && in_match()) psx_mod_write_half(0x8006CE50u + 684u, 0);
}

static void skip_list(void) {
    s_nskip = 0;
    skip(0x801FE000u, 0x2000u);                      /* the stack: what past calls left there */
    for (uint32_t i = 0; k_skip[i][0]; ++i) skip(k_skip[i][0], k_skip[i][1]);
    skip(0x8006E3A8u, 0x12F8u);                      /* the closing circle's packets: each on its own view */
    if (in_match()) {
        skip(0x8006B670u, 0x18Cu);                   /* the tables: heads, cursors */
        for (uint32_t i = 0; i < 2; ++i) skip(psx_mod_read_word(0x8006B2C0u + 4u * i), tj_packet_bytes((int)i));
        for (uint32_t t = 0; t < 6; ++t)
            for (uint32_t k = 0; k < 4; ++k)
                skip(psx_mod_read_word(0x8006B670u + 24u * t + 4u * k), 4u * psx_mod_read_half(0x8006B684u + 24u * t));
        skip(0x8006C8F0u + 292u, 4u);                /* the goal icons' size: the HUD option's */
        skip(0x8006C7C0u + 292u, 4u);
        skip(0x8006CA28u + 420u, 96u);
        skip(0x8006CE50u + 420u, 96u);
    }
}
/* the end of the skipped range a is in, or 0 */
static uint32_t skipped(uint32_t a) {
    for (int i = 0; i < s_nskip; ++i) if (a >= s_skip[i].lo && a < s_skip[i].hi) return (s_skip[i].hi + 3u) & ~3u;
    return 0;
}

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
    for (uint32_t a = s_crc_next; a < end; a += 4) {
        const uint32_t to = skipped(a);
        if (to) { a = to - 4u; continue; }
        uint32_t w = psx_mod_read_word(a);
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

static int slot_ready(int slot, uint32_t frame) {
    return s_have[slot][frame % RING] == frame + 1 &&
           (slot == s_slot || (int32_t)(GetTickCount() - s_at[slot][frame % RING]) >= 0);
}

/* every other player's buttons for the frame are here */
static int remote_ready(uint32_t frame) {
    for (int s = 0; s < s_slots; ++s)
        if (s != s_slot && !slot_ready(s, frame)) return 0;
    return 1;
}

/* The checked memory of the last two checks, kept so that a mismatch can be
 * written out (online_desync_<role>_<frame>.bin, once a session) and the two
 * PCs' files compared: by the time the other PC's checksum arrives the game
 * has moved on. */
#define RB_KEEP_WORDS ((CHECK_TOP - 0x80010000u) / 4u)
static uint32_t* s_rb_keep[2];
static uint32_t s_rb_keep_f[2];
static int s_rb_dumped;

static void rb_check_compare(Peer* p, uint32_t frame) {
    const uint32_t i = (frame / CHECK_EVERY) % 8u;
    if (s_rbc_mine_f[i] != frame || p->rbc_f[i] != frame || frame > s_rbc_sent) return;
    if (s_rbc_mine[i] != p->rbc[i]) {
        fprintf(stdout, "TOMJERRY ONLINE: DESYNC with player %d at frame %u (mine %08X, theirs %08X)\n", p->slot + 1, frame, s_rbc_mine[i], p->rbc[i]);
        fflush(stdout);
        const uint32_t k = (frame / CHECK_EVERY) & 1u;
        if (!s_rb_dumped && s_rb_keep[k] && s_rb_keep_f[k] == frame) {
            char path[96];
            snprintf(path, sizeof path, "online_desync_p%d_%u.bin", s_slot + 1, frame);
            FILE* df = fopen(path, "wb");
            if (df) { fwrite(s_rb_keep[k], 4, RB_KEEP_WORDS, df); fclose(df); s_rb_dumped = 1; }
            say("the games differ at frame %u: memory written to %s", frame, path);
        }
    } else if ((frame / CHECK_EVERY) % 10 == 0) {
        say("frame %u in step with player %d", frame, p->slot + 1);
    }
    p->rbc_f[i] = 0;
}

static void check_compare(Peer* p) {
    if (!s_check_mine_ok || !p->check_ok || p->check_frame != s_check_frame) return;
    p->check_ok = 0;
    if (s_check_mine == p->check) return;
    fprintf(stdout, "TOMJERRY ONLINE: DESYNC with player %d at frame %u (mine %08X, theirs %08X)\n",
            p->slot + 1, s_check_frame, s_check_mine, p->check);
    fflush(stdout);
}

/* one arrived message other than the state; NULL, or why the other PC
 * cannot play with this one */
static const char* handle_message(Peer* p, uint32_t type, const uint8_t* body, uint32_t len) {
    if (type == MSG_PAD && len == sizeof(PadMsg)) {
        PadMsg m;
        memcpy(&m, body, sizeof m);
        if (m.frame >= (s_rb ? s_rb_confirmed : s_frame) && m.frame < s_frame + RING - RB_WINDOW - 2 && !env_on("TJ_ONLINE_NOTCPPADS") &&
            (s_role == ROLE_JOIN || (int)m.slot == p->slot))   /* the host takes each player's from that player */
            remote_store((int)m.slot, m.frame, &m.pad);
    } else if (type == MSG_CHECK && len == 8) {
        uint32_t f, c;
        memcpy(&f, body, 4); memcpy(&c, body + 4, 4);
        if (s_rb) {
            p->rbc[(f / CHECK_EVERY) % 8u] = c;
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
        if (h[2] != s_game) return "the other player has another version of the game (all need the same disc)";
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
    } else if (type == MSG_MARGIN && len == 8) {
        /* The widescreen margin widens the game's own on-screen tests (which
         * objects it moves, animates or marks visible): all the PCs must use
         * the same one, whatever their screens' shapes. The largest: the
         * widest screen still sees everything; the narrower ones draw a
         * little past their sides. The host keeps the largest of all and
         * sends it again at the start. */
        int32_t theirs[2];
        memcpy(theirs, body, 8);
        use_shape(theirs[0], theirs[1]);
        say("display: margin %d, scale %.3f used (theirs %d, %.3f)", (int)s_shape[0], g_tj_cam_xs, (int)theirs[0], theirs[1] / 65536.0f);
    } else if (type == MSG_SESSION && len == 12 && s_role == ROLE_JOIN) {
        uint32_t b[3];
        memcpy(b, body, sizeof b);
        s_hide = b[2] != 0;
        if (b[1] < 2u || b[1] > MAX_PLAYERS || b[0] < 1u || b[0] >= b[1]) return "the host sent a bad start";
        session_players((int)b[1], (int)b[0]);
        say("the host started: %d players, this PC is player %d", s_slots, s_slot + 1);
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
        if (d <= MAX_DELAY) s_delay = (int)d;
    }
    return NULL;
}

/* everything arrived from one PC, up to the state (join: left for ST_LOAD) */
static int handle_messages(Peer* p) {
    uint32_t type, len;
    uint8_t* body;
    while (message(p, &type, &body, &len)) {
        if (type == MSG_STATE) return 1;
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
        const int alive = pump(p);
        if (!handle_messages(p)) return 0;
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
#define GLYPHS        0x80051CBCu   /* letters drawn this frame (300 at most) */
#define BTN_START     0x0008u
#define BTN_UP        0x0010u
#define BTN_DOWN      0x0040u
#define BTN_TRIANGLE  0x1000u
#define BTN_CROSS     0x4000u
#define MENU_LINES    6
#define SELECTION 0x80032646u   /* the main menu's line */

enum { UI_IDLE, UI_MENU, UI_HOSTING, UI_JOINING, UI_NOTICE };
enum { T_ONLINE, T_HOST, T_JOIN, T_BACK, T_WAITING, T_CANCEL, T_CONNECTING, T_FAILED, T_LOST, T_SEARCH, T_SETTINGS,
       T_STARTING, T_LEAVE, T_SHOWN, T_HIDDEN, T_PORT, T_COUNT };
/* in the order of language_of() */
static const char* const s_texts[7][T_COUNT] = {
    { "ONLINE", "HOST", "JOIN", "BACK", "WAITING", "CANCEL", "CONNECTING", "CONNECTION FAILED",
      "CONNECTION LOST", "CHOOSE A ROOM", "DIFFERENT OPTION", "STARTING", "DISCONNECT", "RIVAL SHOWN", "RIVAL HIDDEN", "PORT" },
    { "EN LIGNE", "HEBERGER", "REJOINDRE", "RETOUR", "EN ATTENTE", "ANNULER", "CONNEXION", "CONNEXION ECHOUEE",
      "CONNEXION PERDUE", "CHOISIS UNE PARTIE", "OPTION DIFFERENTE", "DEMARRAGE", "DECONNEXION", "RIVAL VISIBLE", "RIVAL CACHE", "PORT" },
    { "ONLINE", "HOSTEN", "BEITRETEN", "ZURUECK", "WARTE", "ABBRECHEN", "VERBINDE", "VERBINDUNG GESCHEITERT",
      "VERBINDUNG VERLOREN", "WAEHLE EIN SPIEL", "ANDERE OPTION", "START", "TRENNEN", "GEGNER SICHTBAR", "GEGNER VERBORGEN", "PORT" },
    { "EN LINEA", "CREAR", "UNIRSE", "ATRAS", "ESPERANDO", "CANCELAR", "CONECTANDO", "CONEXION FALLIDA",
      "CONEXION PERDIDA", "ELIGE UNA SALA", "OPCION DISTINTA", "EMPEZANDO", "DESCONECTAR", "RIVAL VISIBLE", "RIVAL OCULTO", "PUERTO" },
    { "ONLINE", "OSPITA", "UNISCITI", "INDIETRO", "IN ATTESA", "ANNULLA", "CONNESSIONE", "CONNESSIONE FALLITA",
      "CONNESSIONE PERSA", "SCEGLI UNA STANZA", "OPZIONE DIVERSA", "SI COMINCIA", "DISCONNETTI", "RIVALE VISIBILE", "RIVALE NASCOSTO", "PORTA" },
    { "ONLINE", "HOSTEN", "DEELNEMEN", "TERUG", "WACHTEN", "ANNULEREN", "VERBINDEN", "VERBINDING MISLUKT",
      "VERBINDING VERBROKEN", "KIES EEN SPEL", "ANDERE OPTIE", "STARTEN", "VERBREKEN", "RIVAAL ZICHTBAAR", "RIVAAL VERBORGEN", "POORT" },
    { "ONLINE", "VAERT", "DELTAG", "TILBAGE", "VENTER", "ANNULLER", "FORBINDER", "FORBINDELSE FEJLEDE",
      "FORBINDELSE TABT", "VAELG ET RUM", "ANDEN INDSTILLING", "STARTER", "AFBRYD", "RIVAL VIST", "RIVAL SKJULT", "PORT" },
};

static int s_ui = UI_IDLE, s_ui_sel;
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
    s_ui_sel = 3;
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

/* one line of the page shown: its text ("" empty), 1 when it can be chosen */
static int ui_row(int i, char* out, size_t cap) {
    out[0] = 0;
    switch (s_ui) {
    case UI_MENU: {
        const int t[] = { T_HOST, T_JOIN, hide_wanted() ? T_HIDDEN : T_SHOWN, T_BACK };
        if (i < 4) snprintf(out, cap, "%s", ui_text(t[i]));
        return i < 4;
    }
    case UI_HOSTING:
    case UI_JOINING: {
        const int go = s_state == ST_PING || s_state == ST_SAVE || s_state == ST_SEND || s_state == ST_RELOAD || (s_state == ST_LOAD && s_join_loading);
        if (i == 0) snprintf(out, cap, "%s", ui_text(go ? T_STARTING : s_ui == UI_HOSTING ? T_WAITING : session_on() ? T_CONNECTING : T_SEARCH));
        if (i == 1 && s_ui == UI_HOSTING && !go) snprintf(out, cap, "%s %d", ui_text(T_PORT), s_port);
        if (i == 3) snprintf(out, cap, "%s", ui_text(T_CANCEL));
        return i == 3;
    }
    case UI_NOTICE:
        if (i == 0) snprintf(out, cap, "%s", ui_text(s_notice_text));
        if (i == 1) snprintf(out, cap, "%s", s_notice_more);
        if (i == 3) snprintf(out, cap, "%s", ui_text(T_BACK));
        return i == 3;
    }
    return 0;
}

/* the text drawer's arguments for a line of ours */
static void text_args(struct CPUState* cpu, uint32_t sp, uint32_t text, int x, int y, int size, int grey, int shining) {
    cpu->gpr[4] = text;
    cpu->gpr[5] = (uint32_t)x;
    cpu->gpr[6] = (uint32_t)y;
    cpu->gpr[7] = (uint32_t)size;
    psx_mod_write_word(sp + 16u, (uint32_t)size);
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
static int text_size(const char* s) {   /* long lines in smaller letters: the menu repaints 340 columns */
    const int n = (int)strlen(s);
    return n * 35 > 350 ? 336 / n : 35;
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
    s_in_text = 1;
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
    if (s_ui != UI_IDLE && s_state != ST_PLAY) {
        char t[48];
        if (i == 0 && ui_row(5, t, sizeof t), t[0] && !guest_call(cpu, FN_TEXT, t, LINE_Y(5), 0, 0, 0)) return 0;
        const int can = ui_row(i, t, sizeof t);
        if (!t[0]) return 1;   /* nothing on this line */
        guest_string(cpu->gpr[4], t);
        text_args(cpu, sp, cpu->gpr[4], TEXT_X, LINE_Y(i) + 22, text_size(t), 0, can && i == s_ui_sel);
        return 0;
    }
    if (i == 0 && !guest_call(cpu, FN_TEXT, ui_text(s_state == ST_PLAY ? T_LEAVE : T_ONLINE), LINE_Y(5), sel == 5, 0, 0)) return 0;
    cpu->gpr[6] = (uint32_t)LINE_Y(i);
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
    if (s_ui != UI_IDLE && s_state != ST_PLAY) { cpu->gpr[2] = cpu->gpr[5]; return 1; }
    cpu->gpr[7] = MENU_LINES - 1;
    if (s_state == ST_PLAY) psx_mod_write_word(EDGE_P1, psx_mod_read_word(EDGE_P1) | psx_mod_read_word(EDGE_P2));
    return 0;
}

static void sound(struct CPUState* cpu, int id) { (void)guest_call(cpu, FN_SOUND, NULL, 0, 0, id, 15); }

static void ui_close(void) {
    s_ui = UI_IDLE;
    if (session_on()) tj_online_cancel();
}

/* what Cross and Triangle do on the menu; returns 1 when the game does nothing */
static int action_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != RA_ACTION) return 0;
    const int sel = (int16_t)psx_mod_read_half(SELECTION);
    if (s_state == ST_PLAY) {
        const uint32_t p1 = psx_mod_read_word(EDGE_P1), p2 = psx_mod_read_word(EDGE_P2);
        psx_mod_write_word(DEMO_IN, 1800u);
        cpu->gpr[4] = (p1 | p2) & (BTN_CROSS | BTN_TRIANGLE);
        if (cpu->gpr[4] != BTN_CROSS) return 0;
        if (sel == 5 && ((s_slot ? p2 : p1) & BTN_CROSS) && !psx_modrb_resimulating()) tj_online_cancel();
        if (sel == 0 || sel == 2 || sel == 5) { cpu->gpr[2] = 0; return 1; }
        return 0;
    }
    const uint32_t pad = cpu->gpr[4] & 0xFFFFu;
    if (s_ui == UI_IDLE) {
        if (sel != 5 || pad != BTN_CROSS) return 0;
        s_ui = UI_MENU;
        s_ui_sel = 0;
        sound(cpu, 5);
        psx_mod_write_word(DEMO_IN, 1800u);
        cpu->gpr[2] = 0;
        return 1;
    }
    psx_mod_write_word(DEMO_IN, 1800u);
    if (s_ui == UI_MENU && (pad & (BTN_UP | BTN_DOWN))) {
        s_ui_sel = (s_ui_sel + (pad & BTN_UP ? 3 : 1)) % 4;
        sound(cpu, 2);
    } else if (pad & BTN_TRIANGLE) {
        if (s_ui == UI_MENU) s_ui = UI_IDLE;
        else { ui_close(); s_ui = UI_MENU; s_ui_sel = 0; }
        sound(cpu, 4);
    } else if (pad & BTN_CROSS) {
        sound(cpu, 5);
        if (s_ui == UI_MENU) {
            if (s_ui_sel == 0) { s_ui = UI_HOSTING; s_ui_sel = 3; tj_online_host(0); }
            else if (s_ui_sel == 1) { s_ui = UI_JOINING; s_ui_sel = 3; open_join_window(); }
            else if (s_ui_sel == 2) s_hide_choice = !hide_wanted();
            else s_ui = UI_IDLE;
        } else {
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
    static int s_window_was;
    s_ui_frame++;
    const int st = tj_online_status();
    if (st != s_last_status) {
        if (st == TJ_ONLINE_WAITING) s_ui = UI_HOSTING, s_ui_sel = 3;
        if (st == TJ_ONLINE_CONNECTING) s_ui = UI_JOINING, s_ui_sel = 3;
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
        if (main_menu_shown()) s_abort_match = 0;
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
/* one player's last UDP_FRAMES frames of buttons, to one PC */
static void udp_send_slot(Peer* to, int slot) {
    const uint32_t newest1 = slot == s_slot ? s_last_sent + 1u : s_newest[slot];
    if (!newest1) return;
    UdpPads u;
    memset(&u, 0, sizeof u);
    u.magic = UDP_MAGIC;
    u.slot = (uint32_t)slot;
    u.newest = newest1 - 1u;
    u.sent_ms = GetTickCount();
    u.echo_ms = to->peer_ms;
    u.hold_ms = to->peer_ms ? GetTickCount() - to->peer_ms_at : 0;
    /* rollback play: how far this PC runs past the confirmed frames (x16),
     * so the one further ahead can let the others catch up */
    u.ask_lead = s_rb ? (0x80000000u | (uint32_t)(s_rb_ahead_avg * 16.0f)) : (uint32_t)s_loss_bonus;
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
        if (n != (int)sizeof u || u.magic != UDP_MAGIC || u.slot >= MAX_PLAYERS) continue;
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
        if (u.ask_lead & 0x80000000u) p->ahead = (float)(u.ask_lead & 0xFFFFu) / 16.0f;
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
static int wait_remote(uint32_t frame) {
    const DWORD t0 = GetTickCount();
    int resent = 0;
    while (!remote_ready(frame)) {
        if (!net_poll()) return 0;
        if (remote_ready(frame)) break;
        if (GetTickCount() - t0 > 10000) {
            int who = 0;
            for (int s = 0; s < s_slots; ++s) if (s != s_slot && !slot_ready(s, frame)) { who = s + 1; break; }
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
static struct { uint8_t* data; uint32_t tick; } s_states[STATES];
static uint32_t host_state_size(void) { return tj_state_size() + tj_state_more_size(); }
static void host_state_get(uint8_t* out) { tj_state_save(out); tj_state_more_save(out + tj_state_size()); }
static void host_state_put(const uint8_t* in) { tj_state_load(in); tj_state_more_load(in + tj_state_size()); }

/* the machine went back: tick T holds the frames below T, frame T is next */
static void rb_loaded(uint32_t tick) {
    s_frame = tick;
    const uint32_t i = tick % STATES;
    if (s_states[i].tick == tick + 1u && s_states[i].data) host_state_put(s_states[i].data);
    else say("rollback: the plugins' state of tick %u is missing", tick);
}
static void rb_saved(uint32_t tick) {
    const uint32_t i = tick % STATES;
    if (!s_states[i].data) s_states[i].data = malloc(host_state_size() + 16u);
    if (!s_states[i].data) return;
    host_state_get(s_states[i].data);
    s_states[i].tick = tick + 1u;
}

/* Everything the console's pad reply carries: the analog flag too (a guess
 * kept digital where the real pad was analog gives the game another pad type
 * and its pad buffers part, with no rollback to correct them). */
static int pad_same(const PSXModPad* a, const PSXModPad* b) {
    return a->buttons == b->buttons && a->lx == b->lx && a->ly == b->ly && a->rx == b->rx && a->ry == b->ry &&
           a->analog == b->analog;
}

static uint32_t rb_crc(void) {
    uint32_t h = 2166136261u;
    skip_list();
    for (uint32_t a = 0x80010000u, top = CHECK_END; a < top; a += 4) {
        const uint32_t to = skipped(a);
        if (to) { a = to - 4u; continue; }
        h = (h ^ psx_mod_read_word(a)) * 16777619u;
    }
    return h;
}

/* the game's buttons of a frame. The session's first frames go from the main
 * menu into the game's TWO PLAYER mode by themselves, the same on both PCs. */
static void frame_pads(PSXModPad pads[2], const PSXModPad* all, uint32_t f) {
    for (int i = 0; i < 2; ++i) { pads[i] = all[i]; pads[i].connected = 1; }
    if (f < 40u) {
        for (int i = 0; i < 2; ++i) { neutral(&pads[i]); pads[i].connected = 1; }
        if (f >= 2u && f < 34u) psx_mod_write_half(SELECTION, 1u);
        if (f >= 28u && f < 32u) pads[0].buttons = (uint16_t)~0x4000u;
    }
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

static void rb_step(PSXModPad pads[2], PSXModPad mine) {
    if (s_frame == 0 && !psx_modrb_enabled()) {
        for (uint32_t i = 0; i < STATES; ++i) s_states[i].tick = 0;
        psx_modrb_set_saved(rb_saved);
        psx_modrb_enable(rb_loaded);
        s_rb_confirmed = 0;
        memset(s_used_tag, 0, sizeof s_used_tag);
        for (int s = 0; s < MAX_PLAYERS; ++s) { neutral(&s_last[s]); s_last_frame[s] = 0; }
        s_rb_rollbacks = s_rb_deepest = s_rb_stalls = s_rb_guessed = s_rb_slowed = 0;
        s_rb_ahead_avg = 0.0f;
        s_rb_dumped = 0;
        memset(s_rbc_mine_f, 0, sizeof s_rbc_mine_f);
        for (int i = 0; i < MAX_PEERS; ++i) { memset(s_peer[i].rbc_f, 0, sizeof s_peer[i].rbc_f); s_peer[i].ahead = 0.0f; }
        s_rbc_sent = 0;
        for (int s = 0; s < MAX_PLAYERS; ++s)
            for (int i = 0; i < s_delay; i++) s_at[s][i % RING] = GetTickCount();
        say("rollback play, %d players (own buttons %d frame late, window %d frames)", s_slots, RB_LOCAL_DELAY, RB_WINDOW);
    }
    const int resim = psx_modrb_resimulating();
    if (!net_poll()) return;
    if (!resim) {   /* this player's buttons, fixed once sent */
        const uint32_t ahead = s_frame + (uint32_t)RB_LOCAL_DELAY;
        while ((int32_t)(ahead - s_last_sent) > 0) {
            s_last_sent++;
            local_store(s_last_sent, &mine);
            PadMsg m = { s_last_sent, (uint32_t)s_slot, mine };
            if (!send_msg_all(MSG_PAD, &m, sizeof m)) { close_all(1, "the connection broke"); return; }
        }
        udp_send();
    }
    uint32_t bad = rb_confirm();
    /* too far ahead of what the others confirmed: wait, as lockstep does */
    if (!resim && bad == 0xFFFFFFFFu && s_frame - s_rb_confirmed >= (uint32_t)RB_WINDOW) {
        s_rb_stalls++;
        if (!wait_remote(s_rb_confirmed)) return;
        bad = rb_confirm();
    }
    if (!resim) {
        /* All the PCs see about the same network delay, so the one that is
         * further past its confirmed frames is simply ahead in time: it gives
         * the slowest a little of each frame to catch up (otherwise it would
         * run into the window and stop in jolts). */
        s_rb_ahead_avg = s_rb_ahead_avg * 0.9f + (float)(s_frame - s_rb_confirmed) * 0.1f;
        float peer_ahead = 1e9f;
        for (int i = 0; i < s_npeers; ++i) if (s_peer[i].ahead < peer_ahead) peer_ahead = s_peer[i].ahead;
        if (!s_npeers) peer_ahead = s_rb_ahead_avg;
        const float lead = (s_rb_ahead_avg - peer_ahead) * 0.5f;   /* frames */
        if (lead >= 0.75f && s_frame > 120u) {
            extern void psx_mod_pacer_shift_ms(double ms);
            psx_mod_pacer_shift_ms(lead > 4.0f ? 2.0 : (double)lead * 0.5);   /* the frame cadence, half a ms per frame of lead */
            s_rb_slowed++;
        }
    }
    if (!resim && bad != 0xFFFFFFFFu) {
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
            close_all(1, "the game could not go back far enough");
            return;
        }
        s_rb_rollbacks++;
        if (s_frame - from > s_rb_deepest) s_rb_deepest = s_frame - from;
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
    if (f && f % CHECK_EVERY == 0) {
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
                for (uint32_t w = 0; w < RB_KEEP_WORDS; ++w) s_rb_keep[k][w] = 0x80010000u + w * 4u < top ? psx_mod_read_word(0x80010000u + w * 4u) : 0u;
                s_rb_keep_f[k] = f;
            }
        }
        s_rbc_mine[(f / CHECK_EVERY) % 8u] = rb_crc();
        s_rbc_mine_f[(f / CHECK_EVERY) % 8u] = f;
    }
    {
        const uint32_t next = s_rbc_sent + CHECK_EVERY;
        const uint32_t i = (next / CHECK_EVERY) % 8u;
        if (!resim && s_rbc_mine_f[i] == next && s_rb_confirmed >= next) {
            uint32_t body[2] = { next, s_rbc_mine[i] };
            send_msg_all(MSG_CHECK, body, sizeof body);
            s_rbc_sent = next;
            for (int k = 0; k < s_npeers; ++k) rb_check_compare(&s_peer[k], next);
        }
    }
    if (!resim && f && f % 600u == 0u) {
        float peer_ahead = 0.0f;
        for (int i = 0; i < s_npeers; ++i) if (s_peer[i].ahead > peer_ahead) peer_ahead = s_peer[i].ahead;
        say("rollback: %u rollbacks so far (deepest %u frames), %u frames guessed, %u waits, %u frames slowed; %.1f frames ahead of the confirmed ones (others up to %.1f)",
            s_rb_rollbacks, s_rb_deepest, s_rb_guessed, s_rb_stalls, s_rb_slowed, s_rb_ahead_avg, peer_ahead);
    }
    s_frame++;
    test_ko();
}
#endif

#if defined(_WIN32)
static void online_pads(PSXModPad pads[2]) {
    take_request();
    if (!psx_modrb_resimulating()) ui_tick();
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
    /* this PC's player: the pad on port 1 */
    PSXModPad mine = pads[0];
    mine.connected = 1;
    {   /* test (TJ_ONLINE_AUTOPAD): this player walks about, hits and throws by itself */
        static int s_autopad = -1;
        static uint32_t s_n, s_r = 12345u;
        static uint16_t s_b;
        if (s_autopad < 0) s_autopad = env_on("TJ_ONLINE_AUTOPAD") ? atoi(getenv("TJ_ONLINE_AUTOPAD")) : 0;
        if (s_autopad && s_state == ST_PLAY && !psx_modrb_resimulating()) {
            if (s_n++ % 20u == 0u) {
                static const uint16_t k[] = { 0x10u, 0x20u, 0x40u, 0x80u, 0x30u, 0x60u, 0xC0u, 0x90u };
                s_r = s_r * 1103515245u + 12345u + (uint32_t)s_slot;
                s_b = k[(s_r >> 16) & 7u];
                if (((s_r >> 20) & 3u) == 0u) s_b |= ((s_r >> 22) & 1u) ? 0x4000u : 0x8000u;
            }
            /* menus and the book: Cross now and then */
            if (in_match()) { mine.buttons = (uint16_t)~s_b; mine.analog = 0; }
            else if (s_autopad == 1) mine.buttons = !s_slot && s_n % 60u < 6u && !main_menu_shown() ? (uint16_t)~BTN_CROSS : 0xFFFFu;
        }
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
        /* the message: the plugins' own state, then the console's */
        const uint32_t own = host_state_size();
        uint8_t* m = malloc(4u + own + size);
        int ok = m != NULL;
        if (ok) {
            memcpy(m, &own, 4);
            host_state_get(m + 4);
            memcpy(m + 4u + own, data, size);
            ok = send_msg_all(MSG_STATE, m, (uint32_t)(4u + own + size));
        }
        free(m);
        if (!ok) { free(data); close_all(1, "could not send the state"); return; }
        /* The host loads the state it sent, as the other PC does: what a
         * state does not hold (the disc's and the sound chip's progress
         * inside their current work) then restarts the same on both. */
        if (!psx_mod_state_load(data, size)) { free(data); close_all(1, "could not reload the state"); return; }
        free(data);
        say("state sent (%u + %u bytes)", (unsigned)size, own);
        s_state = ST_RELOAD;
        return;
    }
    case ST_RELOAD:   /* host: its own load of the state sent */
        if (psx_mod_state_pending()) return;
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
            say("state loaded, playing (buttons %d frames late)", s_delay);
            break;   /* the first frame after the load: lockstep frame 0 */
        }
        if (!net_poll()) return;   /* hello, settings, the start, pings, the delay */
        Peer* h = &s_peer[0];
        uint32_t type, len, own;
        uint8_t* body;
        if (!message(h, &type, &body, &len) || type != MSG_STATE) return;
        if (len > 4) memcpy(&own, body, 4);
        if (len <= 4 || own != host_state_size() || len <= 4u + own) { close_all(1, "the other player has a different version of the mod"); return; }
        if (!psx_mod_state_load(body + 4u + own, len - 4u - own)) { close_all(1, "could not load the state"); return; }
        host_state_put(body + 4);
        s_join_loading = 1;
        message_done(h, len);
        return;
    }
    case ST_PLAY:
        break;
    default:
        return;
    }
    if (s_frame == 0 && !psx_modrb_resimulating()) s_ui = UI_IDLE;

    /* lockstep: send this player's buttons for frame + delay, play frame
     * with every player's buttons of frame (neutral before the delay) */
    if (s_frame == 0 && !(s_rb && psx_modrb_enabled())) {
        if (s_rb) s_delay = RB_LOCAL_DELAY;
        memset(s_have, 0, sizeof s_have);
        memset(s_newest, 0, sizeof s_newest);
        for (int s = 0; s < MAX_PLAYERS; ++s)
            for (int i = 0; i < s_delay; i++) {   /* the first frames: nobody presses */
                neutral(&s_pad[s][i % RING]);
                s_have[s][i % RING] = (uint32_t)i + 1;
                s_at[s][i % RING] = 0;
                s_newest[s] = (uint32_t)s_delay;
            }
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
        PadMsg m = { s_last_sent, (uint32_t)s_slot, mine };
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
            snprintf(path, sizeof path, "online_ram_p%d_%u.bin", s_slot + 1, s_frame);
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
static void view_session(int on) {
    if (!on || s_view < 0) {
        psx_mod_set_hidden_area(-1, -1);
        psx_mod_set_hidden_line(-1);
        psx_mod_set_area_remap(-1, -1, -1, -1, 0);
        return;
    }
    const int *own = k_view_rows[s_view & 1], *other = k_view_rows[(s_view ^ 1) & 1];
    psx_mod_set_area_pitch(240);
    psx_mod_set_hidden_area(other[0], other[1]);
    psx_mod_set_hidden_line(119);   /* the line between the views (with the countdown's letters) */
    psx_mod_set_area_remap(own[0], own[1], own[0] + VIEW_LINE0 - own[2], own[1] + VIEW_LINE0 - own[2], VIEW_LINE0 - own[2]);
}

void tj_online_close_centre(struct CPUState* cpu) {
    if (s_view < 0) return;
    const uint32_t own = psx_mod_read_word(0x8006CA20u + 4u * (uint32_t)s_view);
    const uint32_t at = cpu->gpr[29] + 16u;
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
static int banner_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (s_view < 0 || psx_mod_read_word(FN_BANNER) != 0x27BDFFC8u || psx_mod_read_word(cpu->gpr[29] + 28u) != 1u) return 0;
    const int of = (int)cpu->gpr[5] >= 120;      /* y 40: Jerry's, 150: Tom's */
    cpu->gpr[5] = of == (s_view & 1) ? cpu->gpr[5] + (uint32_t)(VIEW_LINE0 - k_view_rows[of][2]) : 400u;
    return 0;
}

static void online_activate(void) {
    static int s_active;
    if (s_active) return;
    s_active = 1;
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
    if (!strcmp(role, "host")) tj_online_host(port);
    else if (!strcmp(role, "join")) tj_online_join((v = getenv("TJ_ONLINE_ADDR")) && v[0] ? v : "127.0.0.1", port);
}

int tj_online_playing(void) { return s_state == ST_PLAY; }

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_online_plugin) {
    InitializeCriticalSection(&s_req_lock);
    const char* v;
    if ((v = getenv("TJ_ONLINE_DELAY")) && v[0] && atoi(v) >= 0 && atoi(v) <= MAX_DELAY) {
        s_delay = atoi(v);
        s_delay_fixed = 1;
    }
    (void)psx_mod_register_activation_plugin("tomjerry.online", online_activate);
    (void)psx_mod_register_function_filter_plugin("tomjerry.online", FN_TEXT, text_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.online", FN_BANNER, banner_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.online", FN_MOVE, move_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.online", FN_ACTION, action_filter);
}
#else
int tj_online_playing(void) { return 0; }
#endif

