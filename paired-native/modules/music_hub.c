#define _GNU_SOURCE
#include "music_native.h"
#include "music_frame.h"
#include "cover_session.h"
#include "music_ha.h"
#include "native_peer.h"
#include "rf_ota.h"
#include "rf_spi.h"
#include "sha256.h"
#include <pthread.h>
#include <ctype.h>
#include <stdlib.h>
#include <errno.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <unistd.h>
#include <time.h>
#include <stdio.h>

static np_native_peer peer;
static struct sockaddr_in endpoint;
static char host[22];
static unsigned configured_slot;
static uint64_t priority_until;
static rf_frame_t queue[48];
static unsigned head,qlen;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;

typedef struct {uint64_t next;unsigned gap_ms;} rf_pacer;
static int tx(void *ctx,rf_frame_t *f){
 rf_pacer *p=ctx;
 uint64_t now=get_monotonic_ms();
 if(p && now<p->next)return -1;
 if(p)p->next=now+p->gap_ms;
 return rf_send_frame(f);
}
static uint64_t nowms(void){return get_monotonic_ms();}
void music_hub_prioritize(void){
 pthread_mutex_lock(&lock);priority_until=nowms()+350;pthread_mutex_unlock(&lock);
}
int music_hub_receive(const rf_frame_t *f){
 if(f->msg_type!=CA_RF_TYPE)return 0;
 pthread_mutex_lock(&lock);
 if(music_op(f,(uint8_t)configured_slot)&&qlen<48){queue[(head+qlen)%48]=*f;qlen++;}
 pthread_mutex_unlock(&lock);return 1;
}
static int xdigit_lower(unsigned char c){
 if(c>='0'&&c<='9')return c-'0';
 return c>='a'&&c<='f'?c-'a'+10:-1;
}
#ifdef MUSIC_HOST_TEST
static int load_peer(void){
 const char *v=getenv("MUSIC_TEST_PEER");unsigned p=v?(unsigned)atoi(v):0;
 if(p<1024||p>65535)return -1;
 endpoint.sin_family=AF_INET;endpoint.sin_port=htons(p);
 endpoint.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 snprintf(host,sizeof(host),"127.0.0.1:%u",p);
 for(unsigned i=0;i<32;i++)peer.key[i]=(uint8_t)i;
 return 4;
}
#else
static int load_peer(void){
 struct stat st;
 int fd=open("/data/harmony/spotify_pair.peer",O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
 if(fd<0)return -1;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077)){close(fd);return -1;}
 char buf[161],ip[16],key[65],extra;unsigned slot,port;
 ssize_t n=read(fd,buf,sizeof(buf)-1);close(fd);
 if(n<=0||n>=sizeof(buf)-1)return -1;
 buf[n]=0;
 if(sscanf(buf,"%u %15s %u %64s %c",&slot,ip,&port,key,&extra)!=4||slot<1||
    slot>MAX_PAIRED_REMOTES||!port||port>65535||strlen(key)!=64)return -1;
 if(strcmp(ip,"10.254.253.252")&&strcmp(ip,"127.0.0.1"))return -1;
 if(inet_pton(AF_INET,ip,&endpoint.sin_addr)!=1)return -1;
 endpoint.sin_family=AF_INET;endpoint.sin_port=htons(port);
 snprintf(host,sizeof(host),"%s:%u",ip,port);
 for(unsigned i=0;i<32;i++){
  int a=xdigit_lower(key[2*i]),b=xdigit_lower(key[2*i+1]);if(a<0||b<0)return -1;
  peer.key[i]=(uint8_t)(a*16+b);
 }
 return (int)slot;
}
#endif
static int random_nonce(char out[33]){
 uint8_t a[16];
 int fd=open("/dev/urandom",O_RDONLY|O_CLOEXEC);
 if(fd<0)return -1;
 ssize_t n=read(fd,a,sizeof(a));close(fd);if(n!=(ssize_t)sizeof(a))return -1;
 for(unsigned i=0;i<16;i++)snprintf(out+2*i,3,"%02x",a[i]);
 return 0;
}
static int waitfd(int fd,short events,uint64_t stop){
 uint64_t now=nowms();if(now>=stop)return -1;
 struct pollfd p={fd,events,0};return poll(&p,1,(int)(stop-now))>0?0:-1;
}
static int http(const char *route,const char *control,unsigned char *raw,size_t capacity,
                const unsigned char **body,size_t *outlen){
 char nonce[33],stamp[24],req[420];int len;
 if(random_nonce(nonce))return -1;
 snprintf(stamp,sizeof(stamp),"%lu",(unsigned long)time(NULL));
 if(!control && (!strcmp(route,"snapshot-v2")||!strcmp(route,"cover-v2")))
  len=np_v2_request(&peer,route,nonce,stamp,host,req,sizeof(req));
 else{
  char proof[65],msg[128];
  const char *method=control?"POST":"GET",*payload=control?control:"";
  int m=snprintf(msg,sizeof(msg),"req\n%s\n%s\n%s\n%s\n%s",method,route,stamp,nonce,payload);
  if(m<0||(size_t)m>=sizeof(msg))return -1;
  sha256_hmac_hex(peer.key,sizeof(peer.key),(unsigned char*)msg,(size_t)m,proof);
  len=snprintf(req,sizeof(req),"%s /api/harmony_touch_spotify/v1/%s HTTP/1.0\r\n"
     "Host: %s\r\nX-Touch-Time: %s\r\nX-Touch-Nonce: %s\r\nX-Touch-Proof: %s\r\n"
     "Content-Length: %zu\r\nConnection: close\r\n\r\n%s",method,route,host,stamp,nonce,proof,strlen(payload),payload);
 }
 if(len<=0||(size_t)len>=sizeof(req))return -1;
 int fd=socket(AF_INET,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);if(fd<0)return -1;
 uint64_t stop=nowms()+850;int status=-1;
 if(connect(fd,(struct sockaddr*)&endpoint,sizeof(endpoint))<0){
  if(errno!=EINPROGRESS||waitfd(fd,POLLOUT,stop))goto done;
  int e=0;socklen_t z=sizeof(e);if(getsockopt(fd,SOL_SOCKET,SO_ERROR,&e,&z)||e)goto done;
 }
 for(unsigned off=0;off<(unsigned)len;){
  if(waitfd(fd,POLLOUT,stop))goto done;
  ssize_t n=send(fd,req+off,(unsigned)len-off,MSG_NOSIGNAL);
  if(n>0)off+=(unsigned)n;else if(n==0||(errno!=EAGAIN&&errno!=EINTR))goto done;
 }
 for(size_t off=0;off<capacity;){
  if(waitfd(fd,POLLIN,stop))goto done;
  ssize_t n=recv(fd,raw+off,capacity-off,0);
  if(n>0)off+=(size_t)n;
  else if(n==0){status=np_v2_reply(&peer,nonce,raw,off,body,outlen);break;}
  else if(errno!=EAGAIN&&errno!=EINTR)goto done;
 }
done:
 close(fd);return status;
}
static int radio_busy(void){
 pthread_mutex_lock(&lock);int user=nowms()<priority_until;pthread_mutex_unlock(&lock);
 return user||g_config_push_running||g_pairing_mode||is_ota_busy();
}
static void *worker(void *arg){
 (void)arg;
 static rf_pacer pacer={.gap_ms=8};
 static ca_hub_session hub={.tx=tx,.ctx=&pacer};
 static ca_image available;
 uint64_t last_diagnostic=0;
 unsigned reported_phase=0;
 static unsigned char raw[17408],snapshot[MUSIC_MAX],ha_payload[HA_PACKET];
 uint64_t published=0,valid_until=0,last_control=0,next_read=0,interested_until=0,cover_start=0;
 unsigned snaplen=0,meta_id=0,meta_pos=0;
 unsigned ha_id=0,ha_pos=0,ha_len=0,ha_page_index=0;
 uint64_t ha_open_until=0,ha_last_action=0,ha_token_until=0;
 ha_page authorized={0};
 unsigned ha_action_id=0;
 uint16_t last_action_id=0;
 uint8_t seq=0;
 while(g_running){
  rf_frame_t f;int had=0;
  pthread_mutex_lock(&lock);
  if(qlen){f=queue[head];head=(head+1)%48;qlen--;had=1;}
  pthread_mutex_unlock(&lock);
  uint64_t now=nowms();
  if(radio_busy()){
   if(hub.phase && (g_config_push_running||g_pairing_mode||is_ota_busy()))ca_hub_tick(&hub,now,1);
   meta_id=ha_id=0;usleep(10000);continue;
  }
  if(!configured_slot||!g_paired_remotes[configured_slot-1].active){
   if(hub.phase)ca_hub_tick(&hub,now,1);
   meta_id=ha_id=0;interested_until=ha_open_until=ha_token_until=0;
   usleep(20000);continue;
  }
  if(had){
   unsigned op=music_op(&f,(uint8_t)configured_slot),id=music_id(&f);
   if(op==MUSIC_META_REQ&&id){
    interested_until=now+6500;
    if(snaplen&&now<valid_until){meta_id=id;meta_pos=0;}
   }else if(op==MUSIC_CONTROL&&id&&now<interested_until&&
            id!=last_action_id&&now>=last_control+350&&f.payload[2]>=1&&f.payload[2]<=3){
    const unsigned char *body;size_t len;
    last_action_id=(uint16_t)id;last_control=now;
    char a[2]={(char)('0'+f.payload[2]),0};
    (void)http("control",a,raw,sizeof(raw),&body,&len);
    next_read=0;
   }else if(op==MUSIC_HA_REQ&&id&&f.payload[2]<=(HA_COUNT-1)/HA_PAGE){
    const unsigned char *body;size_t len;ha_page page;
    ha_open_until=now+6500;ha_page_index=f.payload[2];
    if(http("devices",NULL,raw,sizeof(raw),&body,&len)==200&&
       ha_provider_page(body,len,ha_page_index,&page)==0){
     int written=ha_page_encode(&page,ha_payload,sizeof(ha_payload));
     if(written>0){ha_len=(unsigned)written;ha_pos=0;ha_id=id;authorized=page;ha_token_until=nowms()+5000;}
    }
   }else if(op==MUSIC_HA_CONTROL&&id&&id!=ha_action_id&&now<ha_open_until&&
            now>=ha_last_action+1500){
    unsigned match=0;
    if(now<ha_token_until)for(unsigned i=0;i<authorized.count;i++){
     if(authorized.rows[i].state&&!memcmp(authorized.rows[i].token,f.payload+5,8)){
      match++;authorized.rows[i].state=0;
     }
    }
    if(match==1){
     char token[17];const unsigned char *body;size_t len;ha_action_id=id;ha_last_action=now;
     for(unsigned i=0;i<8;i++)snprintf(token+2*i,3,"%02x",f.payload[5+i]);
     (void)http("device_action",token,raw,sizeof(raw),&body,&len);
    }
   }else if(op==CA_RF_REQUEST){
    if(now>=valid_until||!published||available.meta.key!=published){
     if(now>=last_diagnostic+1000){printf("[spotify-radio] cover request without current image\n");fflush(stdout);last_diagnostic=now;}
     continue;
    }
    unsigned old=hub.id;
    if(ca_hub_request(&hub,&f,(uint8_t)configured_slot,1,&available,now)==CA_OK&&hub.phase&&old!=hub.id)
     {cover_start=now;reported_phase=hub.phase;
      printf("[spotify-radio] cover begin bytes=%u gap=%u\n",hub.image.meta.len,pacer.gap_ms);fflush(stdout);}
   }else if(op==CA_RF_REPLY){
    unsigned prev_round=hub.round;
    if(ca_hub_reply(&hub,&f,now)){
     if(hub.round>prev_round&&pacer.gap_ms<16)pacer.gap_ms+=2;
     if(!hub.phase){

     printf("[spotify-radio] cover result=%d ms=%llu bytes=%u data=%u queries=%u retry=%u\n",
            hub.result,(unsigned long long)(cover_start?now-cover_start:0),hub.image.meta.len,
            hub.stats.data_sent,hub.stats.queries,hub.stats.recovery);
      fflush(stdout);
      if(hub.stats.recovery==0&&pacer.gap_ms>8)pacer.gap_ms--;
     }
    }
   }
  }
  if(ha_id){
   unsigned left=ha_len-ha_pos,take=left<MUSIC_BLOCK?left:MUSIC_BLOCK;
   music_frame(&f,(uint8_t)configured_slot,++seq,MUSIC_HA_DATA,ha_id,ha_pos/MUSIC_BLOCK,
               ha_len,ha_payload+ha_pos,take);
   if(tx(NULL,&f)==0){ha_pos+=take;if(ha_pos==ha_len)ha_id=0;}
  }else if(meta_id){
   unsigned left=snaplen-meta_pos,take=left<MUSIC_BLOCK?left:MUSIC_BLOCK;
   music_frame(&f,(uint8_t)configured_slot,++seq,MUSIC_META_DATA,meta_id,meta_pos/MUSIC_BLOCK,
               snaplen,snapshot+meta_pos,take);
   if(tx(NULL,&f)==0){meta_pos+=take;if(meta_pos==snaplen)meta_id=0;}
  }else if(hub.phase){
   reported_phase=hub.phase;
   ca_hub_tick(&hub,now,0);
   if(!hub.phase){
    printf("[spotify-radio] cover timeout phase=%u result=%d data=%u queries=%u retry=%u\n",
           reported_phase,hub.result,hub.stats.data_sent,hub.stats.queries,hub.stats.recovery);fflush(stdout);
   }
  }
  else if(now<interested_until&&now>=next_read){
   const unsigned char *body;size_t len;uint64_t key;
   next_read=now+650;
   if(http("snapshot-v2",0,raw,sizeof(raw),&body,&len)==200&&
      len+2<=sizeof(snapshot)&&ca_snapshot_key(body,len,&key)==0){
    published=key;valid_until=nowms()+3000;
    memcpy(snapshot,body,len);
    uint16_t crc=np_crc(snapshot,len);
    snapshot[len]=(uint8_t)(crc>>8);snapshot[len+1]=(uint8_t)crc;snaplen=(unsigned)len+2;
    if(key && available.meta.key!=key && !radio_busy()){
     if(http("cover-v2",0,raw,sizeof(raw),&body,&len)==200)
      ca_provider_cover(body,len,key,&available);
    }
   }
  }
  usleep(hub.phase?4000:6000);
 }
 return NULL;
}
void music_hub_start(void){
 int slot=load_peer();if(slot<0)return;
 pthread_mutex_lock(&lock);configured_slot=(unsigned)slot;pthread_mutex_unlock(&lock);
 pthread_t t;if(!pthread_create(&t,NULL,worker,NULL))pthread_detach(t);
}
