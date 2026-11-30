#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "sha256.h"
#include "spotify.h"
#include "cover_radio.h"

#ifdef TEST_LOCAL_HA
#define LOCAL_IP "127.0.0.1"
#else
#define LOCAL_IP "10.254.253.252"
#endif
#define BASE "/api/harmony_touch_spotify/v1/"
static unsigned char key[32];
static struct sockaddr_in ha;
static char ha_host[16];
static long ha_port;
static int standalone;
static int valid_upstream(uint32_t ipv4) {
#ifdef TEST_LOCAL_HA
  return ipv4 != 0;
#else
  return ipv4 && (ntohl(ipv4)>>24)!=127 && ipv4!=inet_addr(LOCAL_IP);
#endif
}
static struct {char nonce[33]; time_t until;} seen[512];
static int hex(const char *s,size_t n){
  return strlen(s)==n && strspn(s,"0123456789abcdef")==n;
}
static int eq(const char *a,const char *b,size_t n){
  unsigned char v=0;for(size_t i=0;i<n;i++)v|=(unsigned char)(a[i]^b[i]);return !v;
}
static int all(int fd,const void *v,size_t len){
  const char *p=v;while(len){ssize_t n=send(fd,p,len,0);if(n<0&&errno==EINTR)continue;if(n<=0)return -1;p+=n;len-=(size_t)n;}return 0;
}
static void reply(int fd,const char *nonce,int status,const void *body,size_t len){
  char header[256],tag[65],msg[CA_CAP+16+96]; int n;
  if(len>CA_CAP+16)return;
  if(nonce){
    n=snprintf(msg,sizeof(msg),"resp\n%s\n%d\n",nonce,status);
    if(len)memcpy(msg+n,body,len);
    sha256_hmac_hex(key,sizeof(key),(unsigned char*)msg,(size_t)n+len,tag);
    n=snprintf(header,sizeof(header),"HTTP/1.0 %d %s\r\nContent-Length: %zu\r\nContent-Type: application/octet-stream\r\nX-Touch-Proof: %s\r\nConnection: close\r\n\r\n",status,status==200?"OK":"Unavailable",len,tag);
  }else n=snprintf(header,sizeof(header),"HTTP/1.0 %d Rejected\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",status);
  if(all(fd,header,(size_t)n)==0&&len)all(fd,body,len);
}
struct request { char method[5],path[110],stamp[21],nonce[33],proof[65],body[65]; size_t len; };
static int header(char *src,const char *name,char *out,size_t cap){
  size_t k=strlen(name);int found=0;out[0]=0;
  for(char *p=strstr(src,"\r\n");p&&p[2];){
    p+=2;char *e=strstr(p,"\r\n");if(!e)return -1;
    if((size_t)(e-p)>k&&p[k]==':'&&!strncasecmp(p,name,k)){
      if(found++)return -1;
      char *v=p+k+1;while(v<e&&(*v==' '||*v=='\t'))v++;
      if((size_t)(e-v)>=cap)return -1;
      memcpy(out,v,(size_t)(e-v));out[e-v]=0;
    }
    p=e;
  }return found;
}
static int readreq(int fd,struct request *r){
  char b[2049],vers[12],len[8],te[8];size_t off=0;char *end=NULL;
  while(off<sizeof(b)-1&&!end){
    ssize_t n=recv(fd,b+off,sizeof(b)-1-off,0);if(n<=0)return -1;
    if(memchr(b+off,0,(size_t)n))return -1;
    off+=(size_t)n;b[off]=0;end=strstr(b,"\r\n\r\n");
  }
  if(!end)return -1;
  size_t used=(size_t)(end+4-b),got=off-used;
  end[2]=0;
  char *line=strstr(b,"\r\n");if(!line)return -1;
  *line=0;
  int n=0;int f=sscanf(b,"%4s %109s %11s%n",r->method,r->path,vers,&n);
  if(f!=3||b[n]||(strcmp(vers,"HTTP/1.0")&&strcmp(vers,"HTTP/1.1")))return -1;
  *line='\r';
  if(header(b,"X-Touch-Time",r->stamp,sizeof(r->stamp))!=1||
     header(b,"X-Touch-Nonce",r->nonce,sizeof(r->nonce))!=1||
     header(b,"X-Touch-Proof",r->proof,sizeof(r->proof))!=1||
     header(b,"Transfer-Encoding",te,sizeof(te))!=0||
     header(b,"Content-Length",len,sizeof(len))<0)return -1;
  if(len[0]&&strspn(len,"0123456789")!=strlen(len))return -1;
  r->len=(size_t)strtoul(len,NULL,10);
  if(r->len>=sizeof(r->body)||got>r->len)return -1;
  memcpy(r->body,b+used,got);
  while(got<r->len){ssize_t nr=recv(fd,r->body+got,r->len-got,0);if(nr<=0)return -1;got+=(size_t)nr;}
  r->body[r->len]=0;return 0;
}
static int dial_ha(void){
  int s=socket(AF_INET,SOCK_STREAM,0);if(s<0)return -1;
  int flags=fcntl(s,F_GETFL,0);if(flags<0||fcntl(s,F_SETFL,flags|O_NONBLOCK)<0)goto bad;
  if(connect(s,(struct sockaddr*)&ha,sizeof(ha))<0){
    if(errno!=EINPROGRESS)goto bad;
    struct pollfd p={s,POLLOUT,0};if(poll(&p,1,700)<=0)goto bad;
    int e=0;socklen_t z=sizeof(e);if(getsockopt(s,SOL_SOCKET,SO_ERROR,&e,&z)||e)goto bad;
  }
  if(fcntl(s,F_SETFL,flags)<0)goto bad;
  struct timeval t={1,150000};
  setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&t,sizeof(t));setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,&t,sizeof(t));return s;
bad:close(s);return -1;
}
static int proxy(int fd,const struct request *r){
  int s=dial_ha();if(s<0)return -1;
  char b[2048];
  int n=snprintf(b,sizeof(b),"%s %s HTTP/1.0\r\nHost: %s:%ld\r\nX-Touch-Time: %s\r\nX-Touch-Nonce: %s\r\nX-Touch-Proof: %s\r\nContent-Length: %zu\r\nContent-Type: application/octet-stream\r\nConnection: close\r\n\r\n",r->method,r->path,ha_host,ha_port,r->stamp,r->nonce,r->proof,r->len);
  int sent=0;
  if(all(s,b,(size_t)n)==0&&all(s,r->body,r->len)==0){
    size_t total=0;ssize_t q;
    while((q=recv(s,b,sizeof(b),0))>0){total+=(size_t)q;if(total>18432)break;sent=1;if(all(fd,b,(size_t)q)<0)break;}
  }
  close(s);return sent?0:-1;
}
static void handle(int fd){
  struct request r;memset(&r,0,sizeof(r));struct timeval t={0,650000};
  setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&t,sizeof(t));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&t,sizeof(t));
  if(readreq(fd,&r)||strncmp(r.path,BASE,strlen(BASE))){reply(fd,NULL,400,NULL,0);return;}
  const char *route=r.path+strlen(BASE);
  int read=!strcmp(r.method,"GET")&&!r.len, post=!strcmp(r.method,"POST");
  int ha_route=(read&&(!strcmp(route,"inventory")||!strcmp(route,"devices")))||
    (post&&!strcmp(route,"device_action")&&r.len==16&&hex(r.body,16));
  int spotify_route=(read&&(!strcmp(route,"snapshot")||!strcmp(route,"cover")||
                              !strcmp(route,"snapshot-v2")||!strcmp(route,"cover-v2")))||
    (post&&!strcmp(route,"control")&&r.len==1&&r.body[0]>='1'&&r.body[0]<='3');
  if(!ha_route&&!spotify_route){reply(fd,NULL,404,NULL,0);return;}
  time_t now=time(NULL);
  if(strlen(r.stamp)!=10||strspn(r.stamp,"0123456789")!=10||!hex(r.nonce,32)||!hex(r.proof,64)||
      llabs((long long)now-strtoll(r.stamp,NULL,10))>30){reply(fd,NULL,403,NULL,0);return;}
  char msg[200],tag[65];
  int n=snprintf(msg,sizeof(msg),"req\n%s\n%s\n%s\n%s\n",r.method,route,r.stamp,r.nonce);
  memcpy(msg+n,r.body,r.len);
  sha256_hmac_hex(key,sizeof(key),(unsigned char*)msg,(size_t)n+r.len,tag);
  if(!eq(tag,r.proof,64)){reply(fd,NULL,403,NULL,0);return;}
  if(ha_route){if(standalone)reply(fd,r.nonce,404,NULL,0);else if(proxy(fd,&r))reply(fd,r.nonce,503,NULL,0);return;}
  int free_slot=-1;
  for(int i=0;i<512;i++){
    if(seen[i].until<now){if(free_slot<0)free_slot=i;}
    else if(eq(seen[i].nonce,r.nonce,32)){reply(fd,NULL,403,NULL,0);return;}
  }
  if(free_slot<0){reply(fd,NULL,503,NULL,0);return;}
  strcpy(seen[free_slot].nonce,r.nonce);seen[free_slot].until=(time_t)strtoll(r.stamp,NULL,10)+30;
  unsigned char body[CA_CAP+16];size_t len=0;
  int status=spotify_handle(route,*r.body,body,&len);
  reply(fd,r.nonce,status,body,len);
}
int main(int argc,char **argv){
  if(argc!=5){fprintf(stderr,"usage: router PORT ORIGINAL_PEER WORKDIR CONFIGDIR\n");return 2;}
  char *end=NULL;long port=strtol(argv[1],&end,10);
  if(*end||port<1024||port>65535)return 2;
  char key_text[65],page[384],extra;
  standalone=!strcmp(argv[2],"-");
  const char *key_file=argv[2];
  char config_key[384];
  if(standalone){
    int n=snprintf(config_key,sizeof(config_key),"%s/local.key",argv[4]);
    if(n<0||(size_t)n>=sizeof(config_key))return 2;
    key_file=config_key;
  }
  int kfd=open(key_file,O_RDONLY|O_NOFOLLOW);
  struct stat st;
  if(kfd<0||fstat(kfd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077)){if(kfd>=0)close(kfd);return 2;}
  FILE *f=fdopen(kfd,"r");if(!f){close(kfd);return 2;}
  int ok=fgets(page,sizeof(page),f)!=NULL;fclose(f);if(!ok)return 2;
  if(standalone){
    if(sscanf(page,"%64s %c",key_text,&extra)!=1 || !hex(key_text,64))return 2;
  }else{
    if(sscanf(page,"%15s %ld %64s %c",ha_host,&ha_port,key_text,&extra)!=3||!hex(key_text,64)||
       ha_port<1||ha_port>65535||inet_pton(AF_INET,ha_host,&ha.sin_addr)!=1||
       !valid_upstream(ha.sin_addr.s_addr))return 2;
    ha.sin_family=AF_INET;ha.sin_port=htons((uint16_t)ha_port);
  }
  for(size_t i=0;i<32;i++){char h[3]={key_text[i*2],key_text[i*2+1],0};key[i]=(unsigned char)strtoul(h,NULL,16);}
  signal(SIGPIPE,SIG_IGN);
  int s=socket(AF_INET,SOCK_STREAM,0);if(s<0)return 2;
  struct sockaddr_in local={0};local.sin_family=AF_INET;local.sin_port=htons((uint16_t)port);if(inet_pton(AF_INET,LOCAL_IP,&local.sin_addr)!=1)return 2;
  int v=1;setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&v,sizeof(v));
  if(bind(s,(struct sockaddr*)&local,sizeof(local))||listen(s,8))return 2;
  fcntl(s,F_SETFD,FD_CLOEXEC);
  if(spotify_init(argv[3],argv[4]))return 2;
  for(;;){
    struct sockaddr_in source;socklen_t source_n=sizeof(source);
    int fd=accept(s,(struct sockaddr*)&source,&source_n);
    if(fd>=0){
      fcntl(fd,F_SETFD,FD_CLOEXEC);
      if(source.sin_family==AF_INET && source.sin_addr.s_addr==local.sin_addr.s_addr)handle(fd);
      close(fd);
    }else if(errno!=EINTR)return 1;
  }
}
