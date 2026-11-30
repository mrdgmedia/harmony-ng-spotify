#include "cover_radio.h"
#include <string.h>

static uint16_t r16(const uint8_t *p){return (uint16_t)(p[0]<<8|p[1]);}
static uint32_t r32(const uint8_t *p){return ((uint32_t)r16(p)<<16)|r16(p+2);}
static uint64_t r64(const uint8_t *p){return ((uint64_t)r32(p)<<32)|r32(p+4);}
static void w16(uint8_t *p,unsigned x){p[0]=(uint8_t)(x>>8);p[1]=(uint8_t)x;}
static void w32(uint8_t *p,uint32_t x){w16(p,x>>16);w16(p+2,x);}
static void w64(uint8_t *p,uint64_t x){w32(p,(uint32_t)(x>>32));w32(p+4,(uint32_t)x);}
static unsigned count(const ca_meta *m){return (m->len+CA_DATA-1u)/CA_DATA;}
static unsigned nbytes(const ca_meta *m,unsigned i){unsigned n=m->len-i*CA_DATA;return n>CA_DATA?CA_DATA:n;}
static int good(const ca_meta *m){return m->key && m->len && m->len<=CA_CAP &&
 m->width>=40&&m->width<=160&&m->width==m->height;}
static int same(const ca_meta *a,const ca_meta *b){
 return a->key==b->key&&a->crc==b->crc&&a->len==b->len&&a->width==b->width&&a->height==b->height;
}
uint32_t ca_crc(const void *ptr,size_t n){
 const uint8_t *p=ptr;uint32_t c=0xffffffffu;
 while(n--){c^=*p++;for(int i=0;i<8;i++)c=(c>>1)^(0xedb88320u & (0u-(c&1u)));}
 return c^0xffffffffu;
}
static void recent(ca_receiver *r,unsigned i){
 if(r->generation==UINT32_MAX){for(unsigned k=0;k<CA_CACHE;k++)r->used[k]=0;r->generation=0;}
 r->used[i]=++r->generation;
}
void ca_want(ca_receiver *r,uint64_t k){
 if(r->wanted==k)return;
 r->wanted=k;r->live=0;r->id=0;r->cached_id=0;
}
void ca_rx_expire(ca_receiver *r,uint16_t id){if(r&&r->live&&r->id==id)r->live=0;}
const ca_image *ca_display(ca_receiver *r){
 if(!r->wanted)return NULL;
 for(unsigned i=0;i<CA_CACHE;i++)if(r->cache[i].meta.key==r->wanted){recent(r,i);return &r->cache[i];}
 return NULL;
}
int ca_recv(ca_receiver *r,const ca_frame *f,ca_reply *a){
 if(!r||!f||!a||f->len<2||f->len>CA_PAYLOAD)return CA_BAD;
 *a=(ca_reply){CA_BAD,r16(f->bytes),0,0};
 const uint8_t *p=f->bytes;uint16_t id=a->id;
 if(!id)return CA_BAD;
 if(f->op==CA_BEGIN){
  if(f->len!=20)return CA_BAD;
  ca_meta m={r64(p+2),r32(p+10),r16(p+14),r16(p+16),r16(p+18)};
  if(!good(&m))return CA_BAD;
  if(m.key!=r->wanted)return a->status=CA_STALE;
  const ca_image *cached=ca_display(r);
  if(cached&&same(&cached->meta,&m)){r->cached_id=id;r->cached_status=CA_OK;return a->status=CA_CACHED;}
  if(r->live){
   if(id!=r->id)return a->status=CA_STALE;
   return a->status=(same(&m,&r->current.meta)?CA_OK:CA_BAD);
  }
  r->current.meta=m;r->id=id;r->live=1;memset(r->got,0,sizeof(r->got));
  return a->status=CA_OK;
 }
 if(f->op==CA_COMMIT&&f->len==2&&r->cached_id==id)return a->status=r->cached_status;
 if(!r->live||r->id!=id)return a->status=CA_STALE;
 ca_meta *m=&r->current.meta;
 if(f->op==CA_ABORT&&f->len==2){r->live=0;return a->status=CA_OK;}
 if(f->op==CA_DATA_FRAME){
  if(f->len<5)return CA_BAD;
  unsigned i=r16(p+2);
  if(i>=count(m)||f->len!=4+nbytes(m,i))return CA_BAD;
  uint8_t bit=(uint8_t)(1u<<(i%8));uint8_t *dst=r->current.bytes+i*CA_DATA;
  if(r->got[i/8]&bit)return a->status=memcmp(dst,p+4,f->len-4)?CA_BAD:CA_OK;
  memcpy(dst,p+4,f->len-4);r->got[i/8]|=bit;
  return a->status=CA_OK;
 }
 if(f->op==CA_BITMAP&&f->len==4){
  unsigned base=r16(p+2);if(base%CA_WINDOW||base>=count(m))return CA_BAD;
  a->base=(uint16_t)base;
  for(unsigned j=0;j<CA_WINDOW&&base+j<count(m);j++){
   unsigned i=base+j;if(r->got[i/8]&(1u<<(i%8)))a->mask|=(uint16_t)(1u<<j);
  }
  return a->status=CA_OK;
 }
 if(f->op==CA_COMMIT&&f->len==2){
  for(unsigned j=0;j<count(m);j++)if(!(r->got[j/8]&(1u<<(j%8))))return a->status=CA_INCOMPLETE;
  if(m->key!=r->wanted||ca_crc(r->current.bytes,m->len)!=m->crc||
    !r->image_ok||!r->image_ok(r->ctx,&r->current)){
   r->live=0;r->cached_id=id;r->cached_status=CA_BAD;return a->status=CA_BAD;
  }
  unsigned k=0;
  for(unsigned j=0;j<CA_CACHE;j++)
   if(r->cache[j].meta.key==m->key){k=j;break;}
   else if(!r->cache[j].meta.key||r->used[j]<r->used[k])k=j;
  r->cache[k].meta=*m;memcpy(r->cache[k].bytes,r->current.bytes,m->len);recent(r,k);
  r->live=0;r->cached_id=id;r->cached_status=CA_OK;return a->status=CA_OK;
 }
 return CA_BAD;
}
static int busy(const ca_link *l){return l->busy&&l->busy(l->ctx);}
static int query(const ca_link *l,const ca_frame *f,uint16_t id,ca_reply*a,ca_stats*s){
 for(unsigned j=0;j<3;j++){
  if(busy(l))return CA_ABORTED;
  s->queries++;
  if(l->query(l->ctx,f,a)==0&&a->id==id)return a->status;
 }
 return CA_ABORTED;
}
int ca_send(const ca_link*l,const ca_meta*m,uint16_t id,const uint8_t *data,ca_stats*s){
 if(!l||!m||!data||!s||!l->query||!l->data||!id||!good(m)||m->crc!=ca_crc(data,m->len))return CA_BAD;
 memset(s,0,sizeof(*s));ca_frame f={CA_BEGIN,20,{0}};ca_reply a;
 w16(f.bytes,id);w64(f.bytes+2,m->key);w32(f.bytes+10,m->crc);
 w16(f.bytes+14,m->len);w16(f.bytes+16,m->width);w16(f.bytes+18,m->height);
 int rc=query(l,&f,id,&a,s);
 if(rc==CA_CACHED)return rc;
 if(rc!=CA_OK)goto abort;
 for(unsigned base=0;base<count(m);base+=CA_WINDOW){
  uint32_t n=count(m)-base;if(n>CA_WINDOW)n=CA_WINDOW;
  uint16_t mask=(uint16_t)((1u<<n)-1u),need=mask;
  unsigned attempts=0;
  while(need&&attempts<4){
   for(unsigned j=0;j<n;j++)if(need&(1u<<j)){
    if(busy(l)){rc=CA_ABORTED;goto abort;}
    unsigned i=base+j,bytes=nbytes(m,i);
    f.op=CA_DATA_FRAME;f.len=(uint8_t)(4+bytes);w16(f.bytes+2,i);
    memcpy(f.bytes+4,data+i*CA_DATA,bytes);s->data_sent++;
    if(attempts)s->recovery++;
    if(l->data(l->ctx,&f)<0){rc=CA_ABORTED;goto abort;}
   }
   f.op=CA_BITMAP;f.len=4;w16(f.bytes+2,base);
   rc=query(l,&f,id,&a,s);
   if(rc!=CA_OK||a.base!=base||(a.mask&~mask)){if(rc==CA_OK)rc=CA_BAD;goto abort;}
   need=mask&~a.mask;attempts++;
  }
  if(need){rc=CA_INCOMPLETE;goto abort;}
 }
 f.op=CA_COMMIT;f.len=2;rc=query(l,&f,id,&a,s);
 if(rc==CA_OK)return rc;
abort:
 f.op=CA_ABORT;f.len=2;if(!busy(l))l->query(l->ctx,&f,&a);return rc;
}
