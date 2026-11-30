#ifndef COVER_TOUCH_VIEW_H
#define COVER_TOUCH_VIEW_H
#include "cover_session.h"

/* Boundary for the existing Spotify screen. Use from the serialized UI
 * owner, after forwarding its RF inbox. Don't call from a radio RX thread. */
int ca_view_draw_cover(ca_touch_session *, uint64_t current_cover_key,
                       unsigned x,unsigned y,unsigned size);
void ca_view_invalidate_cover(void);
#endif
