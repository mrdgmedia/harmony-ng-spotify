#include "cover_provider.h"
#include <string.h>

enum { SNAP_HEAD=18, SNAP_MAX=18+64+48+48+8, COVER_HEAD=16 };
static uint16_t b16(const uint8_t *p){return (uint16_t)((p[0]<<8)|p[1]);}
static uint32_t b32(const uint8_t *p){return ((uint32_t)b16(p)<<16)|b16(p+2);}
static uint64_t b64(const uint8_t *p){return ((uint64_t)b32(p)<<32)|b32(p+4);}
int ca_snapshot_key(const void *data,size_t n,uint64_t *key){
 const uint8_t *p=data;
 if(!key)return -1;
 *key=0;
 if(!p||n<SNAP_HEAD+8||n>SNAP_MAX||p[0]!=2||p[1]>2||
    p[15]>64||p[16]>48||p[17]>48||n!=SNAP_HEAD+p[15]+p[16]+p[17]+8u)return -1;
 uint64_t k=b64(p+n-8);
 if(!p[1]&&k)return -1;
 *key=k;return 0;
}
int ca_provider_cover(const void *data,size_t n,uint64_t expected,ca_image *out){
 const uint8_t *p=data;
 if(!out)return -1;
 out->meta=(ca_meta){0};
 if(!p||!expected||n<COVER_HEAD+2||n>COVER_HEAD+CA_CAP||b64(p)!=expected)return -1;
 ca_meta m={expected,b32(p+12),(uint16_t)(n-COVER_HEAD),b16(p+8),b16(p+10)};
 if(m.width<40||m.width>160||m.width!=m.height||
    p[COVER_HEAD]!=0xff||p[COVER_HEAD+1]!=0xd8||
    ca_crc(p+COVER_HEAD,m.len)!=m.crc)return -1;
 out->meta=m;memcpy(out->bytes,p+COVER_HEAD,m.len);return 0;
}
