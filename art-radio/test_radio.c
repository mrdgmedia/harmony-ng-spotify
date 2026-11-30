#include "cover_radio.h"
#include "cover_codec.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
 ca_receiver r;
 unsigned dropped_data,dropped_ack,busy_after,data_count,corrupted;
 int drop_forever;
} fixture;
static int offer(void *v,const ca_frame *f){
 fixture *x=v;x->data_count++;unsigned idx=(unsigned)f->bytes[2]*256+f->bytes[3];ca_reply a;
 if(idx==7&&(!x->dropped_data||x->drop_forever)){x->dropped_data++;return 0;}
 if(idx==5&&!x->corrupted){
  int ok=ca_recv(&x->r,f,&a);assert(ok==CA_OK);
 }
 return ca_recv(&x->r,f,&a)==CA_OK?0:-1;
}
static int damaged(void *v,const ca_frame *f){
 fixture *x=v;
 if(f->bytes[2]==0&&f->bytes[3]==7){
  ca_frame wrong=*f;wrong.bytes[5]^=0x40;ca_reply a;
  x->corrupted=1;return ca_recv(&x->r,&wrong,&a)==CA_OK?0:-1;
 }
 return offer(v,f);
}
static int q(void *v,const ca_frame *f,ca_reply *r){
 fixture *x=v; int answer=ca_recv(&x->r,f,r);assert(answer==r->status);
 if(f->op==CA_COMMIT&&!x->dropped_ack++){return -1;}return 0;
}
static int busy(void *v){fixture *x=v;return x->busy_after&&x->data_count>=x->busy_after;}
static void reset(fixture *f){memset(f,0,sizeof(*f));f->r.image_ok=ca_validate_image;}
int main(int argc,char **argv){
 assert(argc>=2);static fixture x;static ca_image img;
 static unsigned char jpeg[180001];static uint16_t display[160*160];
 assert(ca_crc("123456789",9)==0xcbf43926u);
 FILE *in=fopen(argv[1],"rb");assert(in);size_t bytes=fread(jpeg,1,sizeof(jpeg),in);fclose(in);
 assert(ca_encode_jpeg(jpeg,bytes,&img)==0);assert(img.meta.width>=96&&img.meta.len<=3200);img.meta.key=0xc0ffee789abcdef1ull;
 ca_stats s;ca_link l={offer,q,busy,&x};
 reset(&x);ca_want(&x.r,img.meta.key);
 assert(ca_send(&l,&img.meta,7,img.bytes,&s)==CA_OK);
 const ca_image *result=ca_display(&x.r);
 assert(result&&result->meta.len==img.meta.len&&memcmp(result->bytes,img.bytes,img.meta.len)==0);
 assert(ca_decode_rgb565(result,display,160)==0);unsigned nonzero=0;
 for(unsigned i=0;i<160*160;i++)if(display[i])nonzero++;
 assert(nonzero>=4000);
 double ratio=(double)s.queries/(double)s.data_sent;
 printf("%ux%u true-color JPEG: %u bytes, %u data frames (%u resent), %u waiting requests (%.1f%% of data frames)\n",
  img.meta.width,img.meta.height,img.meta.len,s.data_sent,s.recovery,s.queries,100*ratio);
 assert(s.recovery==1&&ratio<.20);
 assert(ca_send(&l,&img.meta,8,img.bytes,&s)==CA_CACHED&&s.data_sent==0&&s.queries==1);
 ca_want(&x.r,img.meta.key+1);assert(ca_display(&x.r)==NULL);
 assert(ca_send(&l,&img.meta,9,img.bytes,&s)==CA_STALE);
 ca_want(&x.r,img.meta.key);assert(ca_display(&x.r)!=NULL);
 printf("Repeat album: zero data frames. Track change never displays stale art.\n");
 reset(&x);ca_want(&x.r,img.meta.key);x.drop_forever=1;
 assert(ca_send(&l,&img.meta,10,img.bytes,&s)==CA_INCOMPLETE&&ca_display(&x.r)==NULL);
 reset(&x);ca_want(&x.r,img.meta.key);l.data=damaged;
 assert(ca_send(&l,&img.meta,11,img.bytes,&s)==CA_BAD&&ca_display(&x.r)==NULL);
 reset(&x);ca_want(&x.r,img.meta.key);l.data=offer;x.busy_after=3;
 assert(ca_send(&l,&img.meta,12,img.bytes,&s)==CA_ABORTED&&s.data_sent==3);
 ca_rx_expire(&x.r,12);x.busy_after=0;
 assert(ca_send(&l,&img.meta,13,img.bytes,&s)==CA_OK);
 printf("Passed recovery, duplicate acknowledgments, corrupt-data rejection, busy-channel cancellation, and 16-bit framebuffer rendering.\n");
 return 0;
}
