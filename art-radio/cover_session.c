#include "cover_session.h"
#include <string.h>

enum { SESSION_MS=12000, REPLY_MS=220, QUERY_TRIES=3, WINDOW_TRIES=4, BURST=4 };
static void put16(uint8_t *p,unsigned v){p[0]=(uint8_t)(v>>8);p[1]=(uint8_t)v;}
static void put32(uint8_t *p,uint32_t v){put16(p,v>>16);put16(p+2,v);}
static void put64(uint8_t *p,uint64_t v){put32(p,(uint32_t)(v>>32));put32(p+4,(uint32_t)v);}
static uint16_t get16(const uint8_t *p){return (uint16_t)(p[0]<<8|p[1]);}
static void finish(ca_hub_session *h,int rc){h->phase=h->waiting=0;h->result=rc;}
static void phase(ca_hub_session *h,uint8_t p){
 h->phase=p;h->attempts=h->waiting=0;h->seq=(uint8_t)((h->seq+1)&0x0f);
}
static void next_window(ca_hub_session *h){
 unsigned end=(h->image.meta.len+CA_DATA-1u)/CA_DATA;
 if(h->base>=end){phase(h,CA_COMMIT);return;}
 unsigned n=end-h->base;if(n>CA_WINDOW)n=CA_WINDOW;
 h->todo=h->mask=(uint16_t)((1u<<n)-1u);h->round=0;
 phase(h,CA_DATA_FRAME);
}
int ca_hub_begin(ca_hub_session *h,const ca_image *im,uint64_t key,
                 uint8_t slot,uint16_t id,uint64_t now){
 if(!h||!im||!h->tx||h->phase||!key||key!=im->meta.key||!id||slot<1||slot>8||
    !im->meta.len||im->meta.len>CA_CAP||im->meta.width<40||
    im->meta.width>160||im->meta.height!=im->meta.width||
    im->meta.crc!=ca_crc(im->bytes,im->meta.len))return CA_BAD;
 h->image.meta=im->meta;memcpy(h->image.bytes,im->bytes,im->meta.len);
 h->slot=slot;h->id=id;h->base=0;h->expires=now+SESSION_MS;
 h->stats=(ca_stats){0};h->result=CA_INCOMPLETE;phase(h,CA_BEGIN);
 return CA_OK;
}
int ca_hub_request(ca_hub_session *h,const rf_frame_t *f,uint8_t paired_slot,
                   int capable,const ca_image *cover,uint64_t now){
 uint16_t id;uint64_t key;
 if(!h||!capable||ca_unpack_request_rf(f,paired_slot,&id,&key)<0||!cover||cover->meta.key!=key)return CA_BAD;
 if(h->slot==paired_slot&&h->id==id&&h->image.meta.key==key&&now<h->expires)
  return h->phase?CA_OK:h->result; /* request duplication cannot restart a transfer */
 if(h->phase){
  /* New snapshot from the same active screen takes priority. Do not let an
     old request replace a newer transfer: the provider may serve only its
     current authenticated image. A different slot cannot preempt. */
  if(h->slot!=paired_slot||h->image.meta.key==key)
   return CA_INCOMPLETE;
  finish(h,CA_ABORTED);
 }
 return ca_hub_begin(h,cover,key,paired_slot,id,now);
}
void ca_hub_tick(ca_hub_session *h,uint64_t now,int radio_busy){
 if(!h||!h->phase)return;
 if(radio_busy||now>=h->expires){finish(h,CA_ABORTED);return;}
 if(h->waiting&&now<h->retry_at)return;
 ca_frame f={h->phase,2,{0}};
 rf_frame_t wire;
 put16(f.bytes,h->id);
 if(h->phase==CA_DATA_FRAME){
  for(unsigned j=0,sent=0;j<CA_WINDOW&&sent<BURST;j++){
   if(!(h->todo&(1u<<j)))continue;
   unsigned i=h->base+j,off=i*CA_DATA,n=h->image.meta.len-off;
   if(n>CA_DATA)n=CA_DATA;
   f.len=(uint8_t)(4+n);put16(f.bytes+2,i);memcpy(f.bytes+4,h->image.bytes+off,n);
   uint8_t next_seq=(uint8_t)((h->seq+1)&0x0f);
   if(ca_pack_rf(&wire,h->slot,next_seq,&f)<0){finish(h,CA_BAD);return;}
   if(h->tx(h->ctx,&wire)<0)return; /* back pressure; retry on next tick */
   h->seq=next_seq;
   h->todo&=(uint16_t)~(1u<<j);h->stats.data_sent++;if(h->round)h->stats.recovery++;
   sent++;
  }
  if(!h->todo)phase(h,CA_BITMAP);
  return;
 }
 if(h->attempts>=QUERY_TRIES){finish(h,CA_ABORTED);return;}
 if(h->phase==CA_BEGIN){
  ca_meta *m=&h->image.meta;f.len=20;put64(f.bytes+2,m->key);put32(f.bytes+10,m->crc);
  put16(f.bytes+14,m->len);put16(f.bytes+16,m->width);put16(f.bytes+18,m->height);
 }else if(h->phase==CA_BITMAP){f.len=4;put16(f.bytes+2,h->base);}
 if(ca_pack_rf(&wire,h->slot,h->seq,&f)<0){finish(h,CA_BAD);return;}
 if(h->tx(h->ctx,&wire)<0)return;
 h->attempts++;h->stats.queries++;h->waiting=1;h->retry_at=now+REPLY_MS;
}
int ca_hub_reply(ca_hub_session *h,const rf_frame_t *f,uint64_t now){
 ca_reply r;
 if(!h||!h->phase||!h->waiting||now>=h->expires||
    ca_unpack_reply_rf(f,h->slot,h->seq,h->phase,&r)<0||r.id!=h->id||
    r.base!=(h->phase==CA_BITMAP?h->base:0)||
    (r.mask&~(h->phase==CA_BITMAP?h->mask:0)))return 0;
 if(r.status!=CA_OK){
  finish(h,r.status==CA_CACHED&&h->phase!=CA_BEGIN?CA_BAD:r.status);return 1;
 }
 if(h->phase==CA_BEGIN){next_window(h);return 1;}
 if(h->phase==CA_COMMIT){finish(h,CA_OK);return 1;}
 h->todo=(uint16_t)(h->mask&~r.mask);
 if(!h->todo){h->base+=CA_WINDOW;next_window(h);}
 else if(++h->round>=WINDOW_TRIES)finish(h,CA_INCOMPLETE);
 else phase(h,CA_DATA_FRAME);
 return 1;
}
void ca_touch_select(ca_touch_session *t,uint8_t slot,uint64_t key,uint16_t id,uint64_t now){
 if(!t)return;
 if(!key||!id||slot<1||slot>8){
  ca_want(&t->rx,0);t->slot=0;t->id=0;t->expires=0;t->requested=0;return;
 }
 /* New UI request must not inherit a half-received image of the same album. */
 ca_rx_expire(&t->rx,t->id);t->rx.cached_id=0;
 ca_want(&t->rx,key);t->slot=slot;t->id=id;t->expires=now+SESSION_MS;t->requested=0;t->request_at=now;
}
int ca_touch_request(ca_touch_session *t,uint64_t now,int capable){
 rf_frame_t f;
 if(!t||!t->tx||!t->id||!capable||now>=t->expires)return CA_ABORTED;
 if(ca_display(&t->rx))return CA_CACHED; /* No radio traffic, not even BEGIN. */
 if(t->rx.live||now<t->request_at)return CA_OK;
 if(t->requested>=QUERY_TRIES)return CA_INCOMPLETE;
 if(ca_pack_request_rf(&f,t->slot,t->request_seq,t->id,t->rx.wanted)<0)return CA_BAD;
 if(t->tx(t->ctx,&f)<0)return CA_INCOMPLETE;
 t->requested++;t->request_seq=(uint8_t)((t->request_seq+1)&0xf);
 t->request_at=now+400;
 return CA_OK;
}
void ca_touch_tick(ca_touch_session *t,uint64_t now,int radio_busy){
 if(t&&t->id&&(radio_busy||now>=t->expires)){
  ca_rx_expire(&t->rx,t->id);t->id=0;
 }
}
int ca_touch_frame(ca_touch_session *t,const rf_frame_t *f,uint64_t now){
 ca_frame msg;ca_reply r;rf_frame_t wire;
 if(!t||!t->tx||!t->id||now>=t->expires||
    ca_unpack_rf(f,t->slot,&t->rx,&msg)<0||get16(msg.bytes)!=t->id)return 0;
 ca_recv(&t->rx,&msg,&r);
 if(msg.op!=CA_DATA_FRAME&&ca_pack_reply_rf(&wire,t->slot,f->seq&0x0f,msg.op,&r)==0)
  t->tx(t->ctx,&wire);
 return 1;
}
