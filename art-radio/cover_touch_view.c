#include "cover_touch_view.h"
#include "cover_display.h"
#include "remote/remote_fb.h"

static ca_display_pixels pixels;
void ca_view_invalidate_cover(void){pixels.key=0;pixels.edge=0;}
int ca_view_draw_cover(ca_touch_session *s,uint64_t key,
                       unsigned x,unsigned y,unsigned size){
 if(!s)return -1;
 const ca_image *image=key&&s->rx.wanted==key?ca_display(&s->rx):NULL;
 int ready=ca_display_prepare(&pixels,image,key);
 if(ready<=0)return ready;
 return ca_display_blit(&pixels,key,g_backbuffer,FB_WIDTH,FB_WIDTH,FB_HEIGHT,x,y,size);
}
