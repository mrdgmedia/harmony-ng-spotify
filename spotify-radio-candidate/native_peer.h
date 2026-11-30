#ifndef NATIVE_SPOTIFY_PEER_H
#define NATIVE_SPOTIFY_PEER_H
#include <stddef.h>
#include "cover_provider.h"
typedef struct {
 unsigned char key[32];
} np_native_peer;
/* Worker-side functions, not the RF dispatch or UI thread. Transport
 * supplies the complete, bounded HTTP response and a fresh request nonce. */
int np_v2_request(const np_native_peer *,const char *route,const char *nonce,
                  const char *stamp,const char *host,char *out,size_t cap);
int np_v2_reply(const np_native_peer *,const char *nonce,const void *response,
                size_t len,const unsigned char **body,size_t *body_len);
#endif
