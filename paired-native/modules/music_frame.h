#ifndef MUSIC_FRAME_H
#define MUSIC_FRAME_H
#include "cover_rf_bridge.h"
#include "now_playing.h"
enum { MUSIC_META_REQ=8, MUSIC_META_DATA=9, MUSIC_CONTROL=10, MUSIC_HA_REQ=11,
       MUSIC_HA_DATA=12, MUSIC_HA_CONTROL=13, MUSIC_BLOCK=20, MUSIC_MAX=196 };
static inline unsigned music_id(const rf_frame_t *f){return f->payload[0]*256u+f->payload[1];}
static inline unsigned music_op(const rf_frame_t *f,uint8_t slot){
 if(!f||!slot||f->dev_slot!=slot||f->report_id!=RF_REPORT_ID||f->sub_id!=0x12||
    f->msg_type!=CA_RF_TYPE||(f->flags&15)!=CA_RF_VERSION)return 0;
 return f->flags>>4;
}
static inline void music_frame(rf_frame_t *f,uint8_t slot,uint8_t seq,unsigned op,
                               unsigned id,unsigned index,unsigned bytes,const void *data,size_t n){
 uint8_t p[25]={(uint8_t)(id>>8),(uint8_t)id,(uint8_t)index,(uint8_t)bytes,0};
 if(data&&n<=MUSIC_BLOCK)memcpy(p+5,data,n);
 rf_build_frame(f,slot,CA_RF_TYPE,seq,(op<<4)|CA_RF_VERSION,p,sizeof(p));
}
static inline bool music_feed(struct np_receiver *r,const rf_frame_t *f,uint16_t id,
                              uint64_t now){
 unsigned index=f->payload[2],size=f->payload[3],flags=f->payload[4];
 if(flags||!id||id!=music_id(f)||size<20||size>MUSIC_MAX||index>=(size+MUSIC_BLOCK-1u)/MUSIC_BLOCK)return false;
 if(!r->collecting){
  if(index || !np_begin(r,id,size))return false;
 }
 if(r->id!=id||r->size!=size)return false;
 unsigned n=size-MUSIC_BLOCK*index;
 if(n>MUSIC_BLOCK)n=MUSIC_BLOCK;
 if(!np_chunk(r,id,index,f->payload+5,n))return false;
 if(r->received!=((1u<<r->chunks)-1u))return false;
 uint16_t crc=(uint16_t)(r->body[size-2]*256u+r->body[size-1]);
 r->size-=2;
 return np_commit(r,id,crc,now);
}
#endif
