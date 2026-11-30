#include "cover_session.h"
#include "cover_codec.h"
#include "cover_provider.h"
#include "cover_display.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
 ca_hub_session hub;
 ca_touch_session touch;
 rf_frame_t down[4], up[2], stale_bitmap;
 unsigned dn,un,ignored,drop,backpressure,commit_ack,calls,max_burst;
 uint64_t now;
} bench;

static int down(void *ctx,rf_frame_t *f){
 bench *b=ctx;b->calls++;
 if(b->backpressure){b->backpressure--;return -1;}
 assert(b->dn<4);b->down[b->dn++]=*f;return 0;
}
static int up(void *ctx,rf_frame_t *f){
 bench *b=ctx;assert(b->un<2);b->up[b->un++]=*f;return 0;
}
static void tick(bench *b,int busy){
 b->calls=0;ca_touch_tick(&b->touch,b->now,busy);ca_hub_tick(&b->hub,b->now,busy);
 assert(b->calls<=4);if(b->calls>b->max_burst)b->max_burst=b->calls;
 for(unsigned i=0;i<b->dn;i++){
  rf_frame_t f=b->down[i];f.seq&=15;
  if(f.flags>>4==CA_DATA_FRAME&&f.payload[2]==0&&f.payload[3]==7&&!b->drop++){continue;}
  if(f.flags>>4==CA_BEGIN){
   rf_frame_t wrong=f;wrong.dev_slot=3;assert(!ca_touch_frame(&b->touch,&wrong,b->now));
   wrong=f;wrong.payload[1]^=1;assert(!ca_touch_frame(&b->touch,&wrong,b->now));
  }
  assert(ca_touch_frame(&b->touch,&f,b->now));
 }
 b->dn=0;
 for(unsigned i=0;i<b->un;i++){
  rf_frame_t f=b->up[i];f.seq&=15;
  if(f.payload[1]==CA_COMMIT&&!b->commit_ack++){continue;}
  if(f.payload[1]==CA_BITMAP){
   if(b->stale_bitmap.msg_type&&b->stale_bitmap.payload[5]!=f.payload[5]){
    /* A delayed, previously valid reply cannot advance a different window,
       even when the radio's 4-bit sequence has wrapped. */
    rf_frame_t old=b->stale_bitmap;old.seq=f.seq;
    assert(!ca_hub_reply(&b->hub,&old,b->now));b->ignored++;
   }
   b->stale_bitmap=f;
  }
  assert(ca_hub_reply(&b->hub,&f,b->now));
  assert(!ca_hub_reply(&b->hub,&f,b->now));
 }
 b->un=0;b->now+=5;
}
static void start(bench *b,const ca_image *im,uint16_t id){
 ca_touch_select(&b->touch,4,im->meta.key,id,b->now);
 rf_frame_t req;assert(ca_pack_request_rf(&req,4,29,id,im->meta.key)==0);req.seq&=15;
 assert(ca_hub_request(&b->hub,&req,4,0,im,b->now)==CA_BAD);
 assert(ca_hub_request(&b->hub,&req,3,1,im,b->now)==CA_BAD);
 req.payload[9]^=1;assert(ca_hub_request(&b->hub,&req,4,1,im,b->now)==CA_BAD);
 req.payload[9]^=1;assert(ca_hub_request(&b->hub,&req,4,1,im,b->now)==CA_OK);
 unsigned old_phase=b->hub.phase;
 assert(ca_hub_request(&b->hub,&req,4,1,im,b->now)==CA_OK&&b->hub.phase==old_phase);
}
static void request_from_touch(bench *b,const ca_image *im,uint16_t id){
 ca_touch_select(&b->touch,4,im->meta.key,id,b->now);
 assert(ca_touch_request(&b->touch,b->now,0)==CA_ABORTED&&!b->un);
 if(ca_display(&b->touch.rx)){
  assert(ca_touch_request(&b->touch,b->now,1)==CA_CACHED&&!b->un);return;
 }
 assert(ca_touch_request(&b->touch,b->now,1)==CA_OK&&b->un==1);
 assert(ca_touch_request(&b->touch,b->now+399,1)==CA_OK&&b->un==1);
 b->un=0; /* intentionally lose the first request */
 b->now+=400;
 assert(ca_touch_request(&b->touch,b->now,1)==CA_OK&&b->un==1);
 assert(ca_hub_request(&b->hub,&b->up[0],4,1,im,b->now)==CA_OK);
 b->un=0;
}
static void run(bench *b){
 for(unsigned ticks=0;b->hub.phase&&ticks<2500;ticks++)tick(b,0);
 assert(!b->hub.phase);
}
static size_t read_fixture(const char *path,unsigned char *dest,size_t cap){
 FILE *fp=fopen(path,"rb");assert(fp);
 size_t n=fread(dest,1,cap,fp);
 assert(feof(fp)&&!ferror(fp));fclose(fp);return n;
}
int main(int argc,char **argv){
 static bench b;static ca_image im;
 static unsigned char photo[180001];static uint16_t pixels[160*160];
 if(argc==4){
  size_t sn=read_fixture(argv[2],photo,sizeof(photo));uint64_t key;
  assert(ca_snapshot_key(photo,sn,&key)==0&&key);
  size_t cn=read_fixture(argv[3],photo,sizeof(photo));
  assert(ca_provider_cover(photo,cn,key^1,&im)<0&&!im.meta.key);
  photo[cn-1]^=1;assert(ca_provider_cover(photo,cn,key,&im)<0&&!im.meta.key);
  photo[cn-1]^=1;assert(ca_provider_cover(photo,cn,key,&im)==0);
 }else{
  assert(argc==2);size_t n=read_fixture(argv[1],photo,sizeof(photo));
  assert(ca_encode_jpeg(photo,n,&im)==0);im.meta.key=42;
 }
 uint64_t initial_key=im.meta.key;
 b.hub.tx=down;b.hub.ctx=&b;b.touch.tx=up;b.touch.ctx=&b;
 b.touch.rx.image_ok=ca_validate_image;b.backpressure=1;
 start(&b,&im,42);run(&b);assert(b.hub.result==CA_OK&&b.ignored);
 assert(b.hub.stats.recovery==1&&b.commit_ack==2&&b.max_burst==4);
 const ca_image *d=ca_display(&b.touch.rx);
 assert(d&&d->meta.key==initial_key&&memcmp(d->bytes,im.bytes,im.meta.len)==0);
 assert(ca_decode_rgb565(d,pixels,160)==0);
 static ca_display_pixels display;
 static uint16_t fb[240*320];
 assert(ca_display_prepare(&display,d,d->meta.key)==1);
 assert(ca_display_blit(&display,d->meta.key,fb,240,240,320,40,30,160)==1);
 unsigned offset=(160-display.edge)/2;
 for(unsigned y=0;y<320;y++)for(unsigned x=0;x<240;x++){
  unsigned dy=y-30-offset,dx=x-40-offset;
  uint16_t expected=(dy<display.edge&&dx<display.edge)?pixels[dy*160+dx]:0;
  assert(fb[y*240+x]==expected);
 }
 assert(ca_display_blit(&display,d->meta.key,fb,240,240,320,235,30,160)==-1);
 assert(ca_display_blit(&display,d->meta.key^1,fb,240,240,320,40,30,160)==0);
 printf("Simulated paired transfer: %ux%u, %u bytes, %u data / %u queries, max %u sends per tick, %u obsolete replies ignored.\n",
        d->meta.width,d->meta.height,d->meta.len,b.hub.stats.data_sent,b.hub.stats.queries,b.max_burst,b.ignored);
 request_from_touch(&b,&im,43);assert(!b.hub.phase);
 start(&b,&im,43);run(&b);assert(b.hub.result==CA_CACHED&&b.hub.stats.data_sent==0);
 im.meta.key=initial_key^1;request_from_touch(&b,&im,44);tick(&b,0);tick(&b,0);
 assert(!ca_display(&b.touch.rx));tick(&b,1);
 assert(b.hub.result==CA_ABORTED&&!b.touch.rx.live);
 start(&b,&im,45);tick(&b,0);
 im.meta.key^=8;
 start(&b,&im,46);run(&b);assert(b.hub.result==CA_OK);
 im.meta.key^=16;start(&b,&im,47);tick(&b,0);
 ca_touch_select(&b.touch,0,0,0,b.now);assert(!ca_display(&b.touch.rx));
 b.hub.tx=down;ca_hub_tick(&b.hub,b.hub.expires,0);assert(b.hub.result==CA_ABORTED);
 puts("Passed repeated-cover cache, abort for device traffic, and screen-close/expiry.");
 return 0;
}
