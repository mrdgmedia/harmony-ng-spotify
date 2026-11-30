#ifndef TOUCH_SPOTIFY_H
#define TOUCH_SPOTIFY_H
#include <stddef.h>
int spotify_init(const char *work, const char *config);
int spotify_handle(const char *route,char action,unsigned char *body,size_t *len);
#endif
