#include "cover_rf_bridge.h"

static int valid_slot(uint8_t slot) {return slot>0 && slot<=8;}
static uint16_t un16(const uint8_t *p){return (uint16_t)(p[0]<<8|p[1]);}
static void en16(uint8_t *p,uint16_t v){p[0]=(uint8_t)(v>>8);p[1]=(uint8_t)v;}
static int frame_ok(const rf_frame_t *f,uint8_t slot) {
 return f&&valid_slot(slot)&&f->report_id==RF_REPORT_ID&&f->sub_id==0x12&&
        f->msg_type==CA_RF_TYPE&&(f->flags&0x0f)==CA_RF_VERSION&&((f->dev_slot&0x0f)==slot);
}
static int fixed_len(uint8_t op) {
 switch(op){case CA_BEGIN:return 20;case CA_BITMAP:return 4;case CA_COMMIT:case CA_ABORT:return 2;default:return -1;}
}
int ca_pack_rf(rf_frame_t *f,uint8_t slot,uint8_t seq,const ca_frame *c){
 if(!f||!c||!valid_slot(slot)||!un16(c->bytes))return -1;
 if(c->op==CA_DATA_FRAME){if(c->len<5||c->len>25)return -1;}
 else if(fixed_len(c->op)!=(int)c->len)return -1;
 rf_build_frame(f,slot,CA_RF_TYPE,seq,(uint8_t)((c->op<<4)|CA_RF_VERSION),c->bytes,c->len);
 return 0;
}
int ca_unpack_rf(const rf_frame_t *f,uint8_t slot,const ca_receiver *rx,ca_frame *out){
 if(!out||!frame_ok(f,slot))return -1;
 uint8_t op=f->flags>>4; int len=fixed_len(op);
 if(!un16(f->payload))return -1;
 if(op==CA_DATA_FRAME){
  if(!rx||!rx->live||rx->id!=un16(f->payload))return -1;
  unsigned i=un16(f->payload+2),off=i*CA_DATA;
  if(off>=rx->current.meta.len)return -1;
  unsigned n=rx->current.meta.len-off;
  len=(int)(4+(n>CA_DATA?CA_DATA:n));
 }
 if(len<0)return -1;
 for(unsigned i=(unsigned)len;i<sizeof(f->payload);i++)if(f->payload[i])return -1;
 memset(out,0,sizeof(*out));out->op=op;out->len=(uint8_t)len;
 memcpy(out->bytes,f->payload,(size_t)len);
 return 0;
}
int ca_pack_reply_rf(rf_frame_t *f,uint8_t slot,uint8_t seq,uint8_t op,const ca_reply *a){
 if(!f||!a||!valid_slot(slot)||fixed_len(op)<0||!a->id||a->status<CA_ABORTED||a->status>CA_CACHED)return -1;
 uint8_t p[8]={(uint8_t)(a->status-CA_ABORTED),op,0,0,0,0,0,0};
 en16(p+2,a->id);en16(p+4,a->base);en16(p+6,a->mask);
 rf_build_frame(f,slot,CA_RF_TYPE,seq,(CA_RF_REPLY<<4)|CA_RF_VERSION,p,sizeof(p));
 return 0;
}
int ca_unpack_reply_rf(const rf_frame_t *f,uint8_t slot,uint8_t seq,uint8_t op,ca_reply *out){
 if(!out||!frame_ok(f,slot)||(f->flags>>4)!=CA_RF_REPLY||f->seq!=seq||
    fixed_len(op)<0||f->payload[1]!=op||f->payload[0]>(CA_CACHED-CA_ABORTED)||!un16(f->payload+2))return -1;
 for(unsigned i=8;i<sizeof(f->payload);i++)if(f->payload[i])return -1;
 *out=(ca_reply){(int)f->payload[0]+CA_ABORTED,un16(f->payload+2),un16(f->payload+4),un16(f->payload+6)};
 return 0;
}

int ca_pack_request_rf(rf_frame_t *f,uint8_t slot,uint8_t seq,uint16_t id,uint64_t key){
 if(!f||!valid_slot(slot)||!id||!key)return -1;
 uint8_t p[10];en16(p,id);
 for(unsigned i=0;i<8;i++)p[2+i]=(uint8_t)(key>>(56-8*i));
 rf_build_frame(f,slot,CA_RF_TYPE,seq,(CA_RF_REQUEST<<4)|CA_RF_VERSION,p,sizeof(p));
 return 0;
}
int ca_unpack_request_rf(const rf_frame_t *f,uint8_t slot,uint16_t *id,uint64_t *key){
 if(!id||!key||!frame_ok(f,slot)||(f->flags>>4)!=CA_RF_REQUEST)return -1;
 uint16_t n=un16(f->payload);uint64_t k=0;
 for(unsigned i=2;i<10;i++)k=k<<8|f->payload[i];
 if(!n||!k)return -1;
 for(unsigned i=10;i<sizeof(f->payload);i++)if(f->payload[i])return -1;
 *id=n;*key=k;return 0;
}
