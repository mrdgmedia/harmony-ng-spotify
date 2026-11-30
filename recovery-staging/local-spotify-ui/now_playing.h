#ifndef TOUCH_NOW_PLAYING_H
#define TOUCH_NOW_PLAYING_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { NP_W=240, NP_H=320, NP_ART_EDGE=148, NP_CHUNK=20, NP_BODY_MAX=196, NP_LIVE_MS=15000 };
enum np_state { NP_IDLE, NP_PLAYING, NP_PAUSED, NP_OFFLINE };
enum np_action { NP_NONE, NP_PREVIOUS, NP_PLAY_PAUSE, NP_NEXT, NP_BACK };
enum { NP_CAN_PREVIOUS=1, NP_CAN_PLAY_PAUSE=2, NP_CAN_NEXT=4 };
struct np_snapshot {
    enum np_state state;
    uint8_t controls;
    uint32_t position_ms, duration_ms, artwork_id;
    uint64_t cover_key;
    char title[65], artist[49], source[49];
};
struct np_receiver {
    struct np_snapshot current;
    uint64_t received_ms;
    bool valid, collecting;
    uint16_t id;
    uint8_t size, chunks;
    uint32_t received;
    uint8_t body[NP_BODY_MAX];
};
struct np_painter {
    void *ctx;
    void (*rect)(void *, int, int, int, int, uint16_t);
    void (*text)(void *, int, int, int, bool, uint16_t, const char *);
    bool (*art)(void *, uint32_t, int, int, int);
};
bool np_decode(const uint8_t *,size_t,struct np_snapshot *);
size_t np_encode(const struct np_snapshot *, uint8_t *, size_t);
bool np_begin(struct np_receiver *, uint16_t, unsigned);
bool np_chunk(struct np_receiver *, uint16_t, unsigned, const uint8_t *, size_t);
uint16_t np_crc(const void *, size_t);
bool np_commit(struct np_receiver *, uint16_t, uint16_t, uint64_t);
bool np_live(const struct np_receiver *, uint64_t);
unsigned np_progress_px(const struct np_receiver *, uint64_t, unsigned);
enum np_action np_tap(const struct np_receiver *, uint64_t, int, int);
void np_render(const struct np_receiver *, uint64_t, const struct np_painter *);
#endif
