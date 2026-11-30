#ifndef COVER_RADIO_H
#define COVER_RADIO_H
#include <stddef.h>
#include <stdint.h>

enum { CA_PAYLOAD=25, CA_DATA=21, CA_WINDOW=16, CA_CAP=8192, CA_CACHE=4 };
enum ca_op { CA_BEGIN=1, CA_DATA_FRAME, CA_BITMAP, CA_COMMIT, CA_ABORT };
enum ca_result { CA_OK=0, CA_CACHED=1, CA_STALE=-1, CA_BAD=-2, CA_INCOMPLETE=-3, CA_ABORTED=-4 };
/* Frames must be scoped by the adapter to the paired Hub and selected slot.
   The adapter provides a fresh nonzero session for each attempt. */
typedef struct { uint8_t op, len, bytes[CA_PAYLOAD]; } ca_frame;
typedef struct { int status; uint16_t id, base, mask; } ca_reply;
typedef struct {
 uint64_t key; uint32_t crc;
 uint16_t len, width, height;
} ca_meta;
typedef struct {
 ca_meta meta; uint8_t bytes[CA_CAP];
} ca_image;
typedef struct {
 ca_image current, cache[CA_CACHE];
 uint32_t used[CA_CACHE], generation;
 uint8_t got[((CA_CAP+CA_DATA-1)/CA_DATA+7)/8];
 uint64_t wanted;
 uint16_t id, cached_id;
 uint8_t live;
 int cached_status;
 int (*image_ok)(void*,const ca_image*);
 void *ctx;
} ca_receiver;
typedef struct {
 int (*data)(void *,const ca_frame *);
 int (*query)(void *,const ca_frame *,ca_reply *);
 int (*busy)(void *);
 void *ctx;
} ca_link;
typedef struct {unsigned data_sent, queries, recovery;} ca_stats;

uint32_t ca_crc(const void*,size_t);
void ca_want(ca_receiver*,uint64_t key);
void ca_rx_expire(ca_receiver*,uint16_t session);
const ca_image *ca_display(ca_receiver*);
int ca_recv(ca_receiver*,const ca_frame*,ca_reply*);
int ca_send(const ca_link*,const ca_meta*,uint16_t session,const uint8_t*,ca_stats*);
#endif
