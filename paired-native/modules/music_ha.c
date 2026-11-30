#include "music_ha.h"
#include "now_playing.h"
#include <string.h>
int ha_provider_page(const unsigned char *body,size_t n,unsigned index,ha_page *out){
 if(!body||!out||n<5||body[0]!=2||body[1]>1||body[4])return -1;
 unsigned total=body[2]*256u+body[3];
 if(total>HA_COUNT||index>=(total?((total-1)/HA_PAGE+1):1))return -1;
 ha_page p={.total=total,.page=index,.truncated=body[1]};
 size_t at=5;
 for(unsigned i=0;i<total;i++){
  if(at>=n)return -1;
  unsigned len=body[at++];
  if(!len||len>HA_NAME||n-at<len+9||body[at+len]>2)return -1;
  if(i/HA_PAGE==index){
   ha_row *r=&p.rows[p.count++];
   memcpy(r->name,body+at,len);
   for(unsigned k=0;k<len;k++)
    if((unsigned char)r->name[k]<32||(unsigned char)r->name[k]==127)r->name[k]=' ';
   r->state=body[at+len];memcpy(r->token,body+at+len+1,8);
  }
  at+=len+9;
 }
 if(at!=n)return -1;
 *out=p;return 0;
}
int ha_page_encode(const ha_page *p,uint8_t *out,size_t cap){
 if(!p||!out||p->count>HA_PAGE||p->total>HA_COUNT||p->page>255||cap<HA_PACKET)return -1;
 memset(out,0,HA_PACKET);
 out[0]=2;out[1]=(uint8_t)(p->total>>8);out[2]=(uint8_t)p->total;
 out[3]=(uint8_t)p->page;out[4]=(uint8_t)p->count;out[5]=p->truncated;
 for(unsigned i=0;i<p->count;i++){
  uint8_t *b=out+8+i*HA_ROW;
  b[0]=p->rows[i].state;memcpy(b+1,p->rows[i].token,8);memcpy(b+9,p->rows[i].name,HA_NAME);
 }
 size_t n=8+HA_ROW*p->count;
 uint16_t crc=np_crc(out,n);out[n]=(uint8_t)(crc>>8);out[n+1]=(uint8_t)crc;
 return (int)n+2;
}
int ha_page_decode(const uint8_t *in,size_t n,ha_page *out){
 if(!out||!in||n<10||in[0]!=2||in[4]>HA_PAGE||in[5]>1||in[6]||in[7]||
    n!=8+HA_ROW*in[4]+2u||np_crc(in,n-2)!=(uint16_t)(in[n-2]*256u+in[n-1]))return -1;
 ha_page p={.total=in[1]*256u+in[2],.page=in[3],.count=in[4],.truncated=in[5]};
 unsigned start=p.page*HA_PAGE,left=p.total>start?p.total-start:0;
 if(p.total>HA_COUNT||p.count!=(left>HA_PAGE?HA_PAGE:left)||(!left&&p.page))return -1;
 for(unsigned i=0;i<p.count;i++){
  const uint8_t *b=in+8+i*HA_ROW;
  if(b[0]>2||b[37]||!b[9])return -1;
  p.rows[i].state=b[0];memcpy(p.rows[i].token,b+1,8);memcpy(p.rows[i].name,b+9,HA_NAME);
 }
 *out=p;return 0;
}
