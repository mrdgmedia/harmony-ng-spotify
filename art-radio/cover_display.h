#ifndef COVER_DISPLAY_H
#define COVER_DISPLAY_H
#include "cover_radio.h"

/* View calls on its UI thread. Clear the wallpaper/background as usual first.
 * The return value distinguishes absent art (0) from drawing pixels (1).
 * Pixel buffer is caller-owned (for example the remote's g_backbuffer). */
enum { CA_DISPLAY_MAX=160 };
typedef struct {
 uint64_t key;
 uint16_t edge;
 uint16_t pixels[CA_DISPLAY_MAX*CA_DISPLAY_MAX];
} ca_display_pixels;
int ca_display_prepare(ca_display_pixels *,const ca_image *,uint64_t expected_key);
int ca_display_blit(const ca_display_pixels *,uint64_t expected_key,
                    uint16_t *fb,size_t stride,unsigned width,unsigned height,
                    unsigned left,unsigned top,unsigned box);
#endif
