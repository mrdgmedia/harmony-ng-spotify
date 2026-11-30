#ifndef COVER_PROVIDER_H
#define COVER_PROVIDER_H
#include "cover_radio.h"

/* Input must already have passed the router response HMAC check. */
int ca_snapshot_key(const void *data, size_t n, uint64_t *key);
int ca_provider_cover(const void *data, size_t n, uint64_t expected, ca_image *);
#endif
