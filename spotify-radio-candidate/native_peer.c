#include "native_peer.h"
#include "sha256.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

static int hex(const char *s,size_t n){
 return s&&strlen(s)==n&&strspn(s,"0123456789abcdef")==n;
}
int np_v2_request(const np_native_peer *p,const char *route,const char *nonce,
                  const char *stamp,const char *host,char *out,size_t cap){
 char signed_text[96],tag[65];
 if(!p||!route||(strcmp(route,"cover-v2")&&strcmp(route,"snapshot-v2"))||
    !hex(nonce,32)||!stamp||strlen(stamp)!=10||
    strspn(stamp,"0123456789")!=10||!host||!*host||strlen(host)>21||
    strspn(host,"0123456789.:")!=strlen(host)||!out||!cap)return -1;
 int n=snprintf(signed_text,sizeof(signed_text),"req\nGET\n%s\n%s\n%s\n",route,stamp,nonce);
 if(n<0||(size_t)n>=sizeof(signed_text))return -1;
 sha256_hmac_hex(p->key,sizeof(p->key),(unsigned char*)signed_text,(size_t)n,tag);
 n=snprintf(out,cap,"GET /api/harmony_touch_spotify/v1/%s HTTP/1.0\r\n"
  "Host: %s\r\nX-Touch-Time: %s\r\nX-Touch-Nonce: %s\r\nX-Touch-Proof: %s\r\n"
  "Content-Length: 0\r\nConnection: close\r\n\r\n",route,host,stamp,nonce,tag);
 return n<0||(size_t)n>=cap?-1:n;
}
static const unsigned char *eol(const unsigned char *s,const unsigned char *e){
 while(e-s>=2){if(s[0]=='\r'&&s[1]=='\n')return s;s++;}
 return NULL;
}
static int header(const unsigned char *s,const unsigned char *e,const char *key){
 size_t n=strlen(key);
 return (size_t)(e-s)>n&&s[n]==':'&&!strncasecmp((const char*)s,key,n);
}
int np_v2_reply(const np_native_peer *p,const char *nonce,const void *response,
                size_t len,const unsigned char **body,size_t *body_len){
 enum {HEAD_MAX=1024,BODY_MAX=16384};
 if(!body||!body_len)return -1;
 *body=NULL;*body_len=0;
 if(!p||!hex(nonce,32)||!response||len<17||len>HEAD_MAX+BODY_MAX)return -1;
 const unsigned char *raw=response,*end=raw+len,*limit=raw+(len<HEAD_MAX?len:HEAD_MAX);
 const unsigned char *line=eol(raw,limit);
 if(!line||line-raw<12||(memcmp(raw,"HTTP/1.0 ",9)&&memcmp(raw,"HTTP/1.1 ",9))||
    raw[9]<'1'||raw[9]>'5'||raw[10]<'0'||raw[10]>'9'||raw[11]<'0'||raw[11]>'9'||
    (line-raw>12&&raw[12]!=' '))return -1;
 int status=(raw[9]-'0')*100+(raw[10]-'0')*10+raw[11]-'0';
 size_t size=BODY_MAX+1;
 char supplied[65]={0},tag[65];
 const unsigned char *s=line+2;
 for(;eol(s,limit)!=s;s=line+2){
  line=eol(s,limit);if(!line||memchr(s,0,(size_t)(line-s))||*s==' '||*s=='\t')return -1;
  if(header(s,line,"Transfer-Encoding"))return -1;
  if(header(s,line,"Content-Length")){
   if(size<=BODY_MAX)return -1;
   const unsigned char *v=s+15;while(v<line&&(*v==' '||*v=='\t'))v++;
   if(v==line)return -1;
   size=0;for(;v<line;v++){if(*v<'0'||*v>'9')return -1;size=size*10+(unsigned)(*v-'0');if(size>BODY_MAX)return -1;}
  }else if(header(s,line,"X-Touch-Proof")){
   if(supplied[0])return -1;
   const unsigned char *v=s+14;while(v<line&&(*v==' '||*v=='\t'))v++;
   if(line-v!=64)return -1;
   memcpy(supplied,v,64);if(!hex(supplied,64))return -1;
  }
 }
 if(!supplied[0]||size!=(size_t)(end-s-2)||size>BODY_MAX)return -1;
 unsigned char buf[BODY_MAX+64];
 int n=snprintf((char*)buf,sizeof(buf),"resp\n%s\n%d\n",nonce,status);
 if(n<0||(size_t)n+size>sizeof(buf))return -1;
 memcpy(buf+n,s+2,size);sha256_hmac_hex(p->key,sizeof(p->key),buf,(size_t)n+size,tag);
 unsigned char diff=0;for(unsigned i=0;i<64;i++)diff|=(unsigned char)(tag[i]^supplied[i]);
 if(diff)return -1;
 *body=s+2;*body_len=size;return status;
}
