#ifndef COVER_SESSION_H
#define COVER_SESSION_H
#include "cover_rf_bridge.h"

/* Called by a single event-loop owner, with monotonic time in milliseconds.
 * TX must queue only (no blocking or synchronous reentry). Neither side
 * changes global radio power or any existing UI state. */
typedef int (*ca_tx_fn)(void *, rf_frame_t *);
typedef struct {
 ca_image image;
 ca_stats stats;
 ca_tx_fn tx;
 void *ctx;
 uint64_t expires, retry_at;
 uint16_t id, base, todo, mask;
 uint8_t slot, seq, phase, waiting, attempts, round;
 int result;
} ca_hub_session;
typedef struct {
 ca_receiver rx;
 ca_tx_fn tx;
 void *ctx;
 uint64_t expires, request_at;
 uint16_t id;
 uint8_t slot, requested, request_seq;
} ca_touch_session;

int ca_hub_begin(ca_hub_session *, const ca_image *, uint64_t key,
                 uint8_t slot, uint16_t id, uint64_t now);
int ca_hub_request(ca_hub_session *, const rf_frame_t *, uint8_t paired_slot,
                   int capable, const ca_image *, uint64_t now);
void ca_hub_tick(ca_hub_session *, uint64_t now, int radio_busy);
int ca_hub_reply(ca_hub_session *, const rf_frame_t *, uint64_t now);
void ca_touch_select(ca_touch_session *, uint8_t slot, uint64_t key,
                     uint16_t id, uint64_t now);
/* Caller obtains the capability on the live paired link. The normal
 * playback snapshot is still used when the feature isn't negotiated. */
int ca_touch_request(ca_touch_session *, uint64_t now, int capable);
void ca_touch_tick(ca_touch_session *, uint64_t now, int radio_busy);
int ca_touch_frame(ca_touch_session *, const rf_frame_t *, uint64_t now);
#endif
