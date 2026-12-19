#ifndef TJ_ONLINE_H
#define TJ_ONLINE_H

/* Tom and Jerry in House Trap - two players online (tomjerry_online.c) */

#define TJ_ONLINE_PORT 27470   /* TCP, the game; UDP port + 1: the room search */

enum {
    TJ_ONLINE_OFF,        /* not online */
    TJ_ONLINE_WAITING,    /* host: waiting for the other player */
    TJ_ONLINE_CONNECTING, /* join: looking for the host */
    TJ_ONLINE_STARTING,   /* connected: measuring the delay, sending the state */
    TJ_ONLINE_PLAYING,    /* both PCs running the same game */
    TJ_ONLINE_FAILED      /* see tj_online_message() */
};

/* Requests: safe from any thread, carried out on the game's next frame. */
void tj_online_host(int port);
void tj_online_join(const char* addr, int port);
void tj_online_cancel(void);

int tj_online_status(void);
const char* tj_online_message(void);   /* last event, English, for the log/UI */
int tj_online_is_host(void);

/* split screen while online: the view this PC shows (0 top, 1 bottom), -1 both */
int tj_online_local_view(void);

/* Room search on the local networks (LAN, Radmin, Hamachi...): the hosts
 * waiting for a player announce themselves every second. Call from one
 * thread only (the join window). */
typedef struct {
    char addr[64];
    int port;
    char name[32];
} TjOnlineRoom;

int tj_online_search_start(void);
int tj_online_search_poll(TjOnlineRoom* rooms, int max);   /* rooms seen lately */
void tj_online_search_stop(void);

#endif
