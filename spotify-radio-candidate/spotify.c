#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "cJSON.h"
#include "sha256.h"
#include "spotify.h"
#include "cover_codec.h"

#define API "https://api.spotify.com/v1/me/player"
#define TOKEN "https://accounts.spotify.com/api/token"
static char work[192],conf[192],client[33],refresh[4096],access_token[4096],device[128],current_cover[180];
static unsigned char snapshot[200],cover[2052];
static size_t snaplen,coverlen,cover2len;
static unsigned char cover2[CA_CAP+16];
static time_t retry_cover;
static time_t refreshed,expires,requested,backoff,last_control;
static uint32_t art;
static pthread_mutex_t data=PTHREAD_MUTEX_INITIALIZER, controls=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t demand=PTHREAD_COND_INITIALIZER;
static int pending;
extern size_t make_cover(const unsigned char *,size_t,unsigned char *);

static int filepath(char *out,size_t n,const char *dir,const char *name){int z=snprintf(out,n,"%s/%s",dir,name);return z<0||(size_t)z>=n?-1:0;}
static int writefile(const char *p,const char *v,size_t n){
 int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);if(fd<0)return -1;
 ssize_t z=write(fd,v,n);int err=close(fd);return z==(ssize_t)n&&!err?0:-1;
}
static unsigned char *readfile(const char *p,size_t limit,size_t *n){
 FILE *f=fopen(p,"rb");if(!f)return NULL;
 if(fseek(f,0,SEEK_END)){fclose(f);return NULL;}long length=ftell(f);
 if(length<0||(size_t)length>limit||fseek(f,0,SEEK_SET)){fclose(f);return NULL;}
 unsigned char *v=malloc((size_t)length+1);
 if(!v){fclose(f);return NULL;}
 *n=fread(v,1,(size_t)length,f);fclose(f);
 if(*n!=(size_t)length){free(v);return NULL;}v[*n]=0;return v;
}
static int safe_token(const char *s){
 size_t n=strlen(s);return n>0&&n<4096&&strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~+/=")==n;
}
static int fetch(const char *method,const char *url,const char *bearer,const char *form,unsigned char **body,size_t *len,long limit){
 char temp[220],f[230],ca[230],key[260],out[260],status[260],args[260],cap[20],hdr[4300];
 *body=NULL;*len=0;
 snprintf(temp,sizeof(temp),"%s/fetch.XXXXXX",work);if(!mkdtemp(temp))return 0;
 filepath(f,sizeof(f),conf,"hub_fetch");filepath(ca,sizeof(ca),conf,"cacert.pem");
 filepath(key,sizeof(key),temp,"auth");filepath(out,sizeof(out),temp,"out");filepath(status,sizeof(status),temp,"status");filepath(args,sizeof(args),temp,"form");
 snprintf(cap,sizeof(cap),"%ld",limit);int result=0;
 char *argv[30];size_t n=0;
 argv[n++]=f;argv[n++]="-T";argv[n++]="3";argv[n++]="-X";argv[n++]=(char*)method;
 argv[n++]="--no-redirect";argv[n++]="--max";argv[n++]=cap;argv[n++]="--ca";argv[n++]=ca;
 argv[n++]="--status-file";argv[n++]=status;argv[n++]="-o";argv[n++]=out;
 if(bearer){
  if(!safe_token(bearer))goto done;
  int p=snprintf(hdr,sizeof(hdr),"Authorization: Bearer %s\n",bearer);
  if(writefile(key,hdr,(size_t)p))goto done;
  argv[n++]="--header-file";argv[n++]=key;
 }
 if(form){
  if(writefile(args,form,strlen(form)))goto done;
  argv[n++]="-H";argv[n++]="Content-Type: application/x-www-form-urlencoded";argv[n++]="--data-file";argv[n++]=args;
 }
 argv[n++]=(char*)url;argv[n]=NULL;
 pid_t pid=fork();if(pid<0)goto done;
 if(!pid){
  int nul=open("/dev/null",O_RDWR);if(nul>=0){dup2(nul,STDOUT_FILENO);dup2(nul,STDERR_FILENO);if(nul>2)close(nul);}
  execv(f,argv);_exit(126);
 }
 for(int i=0;;i++){
  int w=0;pid_t r=waitpid(pid,&w,WNOHANG);
  if(r==pid)break;
  if(r<0&&errno!=EINTR)goto done;
  if(i>=120){kill(pid,9);while(waitpid(pid,&w,0)<0&&errno==EINTR){}goto done;}
  usleep(50000);
 }
 size_t statuslen=0;unsigned char *st=readfile(status,16,&statuslen);
 if(st){const char *v=(char*)st; if(!strncmp(v,"status=",7))v+=7; if(strlen(v)>=3&&v[0]>='1'&&v[0]<='5'&&v[1]>='0'&&v[1]<='9'&&v[2]>='0'&&v[2]<='9'&&(!v[3]||v[3]=='\n'||v[3]=='\r'))result=atoi(v);free(st);}
 if(result>=100&&result<=599)*body=readfile(out,(size_t)limit,len);else result=0;
done:
 unlink(key);unlink(out);unlink(status);unlink(args);rmdir(temp);return result;
}
static cJSON *j(cJSON *p,const char *k){return cJSON_GetObjectItemCaseSensitive(p,k);}
static const char *str(cJSON *p,const char *k){cJSON *v=j(p,k);return cJSON_IsString(v)?v->valuestring:"";}
static int yes(cJSON *p,const char *k){return cJSON_IsTrue(j(p,k));}
static uint32_t msec(cJSON *p,const char *k){
 cJSON *v=j(p,k);return !cJSON_IsNumber(v)||!(v->valuedouble>0)?0:v->valuedouble>86400000?86400000:(uint32_t)v->valuedouble;
}
static void u32(unsigned char *p,uint32_t n){p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
static size_t put(unsigned char *out,const char *s,size_t max){
 size_t len=0;
 for(size_t i=0;s[i]&&len<max;){
  unsigned char c=s[i++];size_t k=c<128?0:c>=0xf0&&c<=0xf4?3:c>=0xe0&&c<=0xef?2:c>=0xc2&&c<=0xdf?1:0;
  if(!k){out[len++]=c>=32&&c<127?c:' ';continue;}
  if(len+k+1>max)break;
  int ok=1;for(size_t x=0;x<k;x++){if(!s[i+x]||((unsigned char)s[i+x]&0xc0)!=0x80){ok=0;break;}}
  if(!ok){out[len++]=' ';continue;}out[len++]=c;memcpy(out+len,s+i,k);len+=k;i+=k;
 }
 while(len&&out[len-1]==' ')len--;
 return len;
}
static int cover_allowed(const char *s){
 const char *prefix="https://i.scdn.co/image/";size_t l=strlen(prefix);
 if(strncmp(s,prefix,l))return 0;
 s+=l;size_t n=strlen(s);return n>0&&n<=112&&strspn(s,"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")==n;
}
static const char *cover_url(cJSON *item){
 cJSON *list=j(j(item,"album"),"images"),*im=NULL;const char *best="";uint32_t rank=UINT32_MAX;
 cJSON_ArrayForEach(im,list){uint32_t w=msec(im,"width");const char *u=str(im,"url");
  if(w>640||!cover_allowed(u))continue;
  /* Prefer the smallest useful rendition, then the largest smaller cover.
     An unknown dimension is a last resort; decoding still enforces limits. */
  uint32_t r=w>=160?w:w?2000-w:3000;
  if(r<rank){rank=r;best=u;}}
 return best;
}
static void encode(cJSON *p,unsigned char *out,size_t *len,char name[128],char url[180]){
 cJSON *item=j(p,"item"),*dev=j(p,"device"),*dis=j(j(p,"actions"),"disallows");
 const char *title=str(item,"name"),*id=str(dev,"id");int playing=yes(p,"is_playing");
 memset(out,0,200);out[0]=1;*len=18;name[0]=url[0]=0;
 if(!*title)return;
 out[1]=playing?1:2;
 if(*id&&strlen(id)<128&&strspn(id,"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")==strlen(id)&&!yes(dev,"is_restricted")){
  strcpy(name,id);out[2]=(yes(dis,"skipping_prev")?0:1)|(yes(dis,playing?"pausing":"resuming")?0:2)|(yes(dis,"skipping_next")?0:4);
 }
 uint32_t duration=msec(item,"duration_ms"),pos=msec(p,"progress_ms");
 u32(out+3,pos<duration?pos:duration);u32(out+7,duration);
 size_t posn=18;out[15]=put(out+posn,title,64);posn+=out[15];
 char names[512]="";size_t used=0;cJSON *x=NULL;
 cJSON_ArrayForEach(x,j(item,"artists")){
  const char *s=str(x,"name");if(!*s)continue;
  int m=snprintf(names+used,sizeof(names)-used,"%s%s",used?", ":"",s);
  if(m<0||(size_t)m>=sizeof(names)-used)break;
  used+=(size_t)m;
 }
 out[16]=put(out+posn,names,48);posn+=out[16];
 const char *devname=str(dev,"name");out[17]=put(out+posn,*devname?devname:"Spotify",48);*len=posn+out[17];
 strcpy(url,cover_url(item));
}
static int renew(void){
 char form[12500],path[240];size_t at=0,n=0;unsigned char *body=NULL;
 if(!*refresh||!*client)return 0;
 at=(size_t)snprintf(form,sizeof(form),"grant_type=refresh_token&client_id=%s&refresh_token=",client);
 static const char hx[]="0123456789ABCDEF";
 for(size_t i=0;refresh[i];i++){
  unsigned char c=refresh[i];if(strchr("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-._~",c))form[at++]=c;
  else {form[at++]='%';form[at++]=hx[c>>4];form[at++]=hx[c&15];}
 }
 form[at]=0;
 int code=fetch("POST",TOKEN,NULL,form,&body,&n,16000);
 cJSON *v=code==200&&body?cJSON_Parse((char*)body):NULL;free(body);
 const char *a=str(v,"access_token"),*r=str(v,"refresh_token");int ok=safe_token(a);
 if(ok){
  strcpy(access_token,a);uint32_t seconds=msec(v,"expires_in");
  expires=time(NULL)+(seconds>90&&seconds<=86400?seconds-60:60);
  if(safe_token(r)&&strcmp(refresh,r)){
   char tmp[240];filepath(path,sizeof(path),conf,"refresh");filepath(tmp,sizeof(tmp),conf,"refresh.new");
   if(!writefile(tmp,r,strlen(r))&&!rename(tmp,path))strcpy(refresh,r);else unlink(tmp);
  }
 }
 cJSON_Delete(v);return ok;
}
static void *worker(void *unused){
 (void)unused;
 for(;;){
  pthread_mutex_lock(&data);
  while(!pending)pthread_cond_wait(&demand,&data);
  pending=0;time_t now=time(NULL);if(now<backoff){pthread_mutex_unlock(&data);continue;}
  int need=!access_token[0]||expires<=now;pthread_mutex_unlock(&data);
  if(need){
   pthread_mutex_lock(&data);int ok=renew();if(!ok)backoff=time(NULL)+20;pthread_mutex_unlock(&data);if(!ok)continue;
  }
  unsigned char *b=NULL;size_t n=0;int code=fetch("GET",API,access_token,NULL,&b,&n,100000);
  cJSON *p=code==200&&b?cJSON_Parse((char*)b):NULL;free(b);
  if(!p&&code!=204){
   pthread_mutex_lock(&data);if(code==401)expires=0;backoff=time(NULL)+(code==429?45:4);pthread_mutex_unlock(&data);continue;
  }
  unsigned char snap[200];size_t z;char id[128],url[180];
  encode(p,snap,&z,id,url);cJSON_Delete(p);
  pthread_mutex_lock(&data);
  if(strcmp(current_cover,url)){strcpy(current_cover,url);art=0;coverlen=cover2len=0;retry_cover=0;}
  int want=*url&&(!art||!cover2len)&&time(NULL)>=retry_cover;
  if(art)u32(snap+11,art);
  memcpy(snapshot,snap,z);snaplen=z;strcpy(device,id);refreshed=time(NULL);
  pthread_mutex_unlock(&data);
  if(want){
   b=NULL;code=fetch("GET",url,NULL,NULL,&b,&n,180000);
   ca_image img;unsigned char png[2048],legacy_hash[32],cover_hash[32];
   size_t k=0;int got_v2=0;
   if(code==200&&b&&n){
    got_v2=ca_encode_jpeg(b,n,&img)==0;
    k=make_cover(b,n,png);
    if(k&&k<=2048)sha256_hash(png,k,legacy_hash);else k=0;
    if(got_v2)sha256_hash(img.bytes,img.meta.len,cover_hash);
   }
   pthread_mutex_lock(&data);
   retry_cover=time(NULL)+12;
   if(k){
    uint32_t a=(uint32_t)legacy_hash[0]<<24|(uint32_t)legacy_hash[1]<<16|(uint32_t)legacy_hash[2]<<8|legacy_hash[3];
    if(!a)a=1;
    art=a;u32(cover,a);memcpy(cover+4,png,k);coverlen=k+4;u32(snapshot+11,a);
   }
   if(got_v2){
    memcpy(cover2,cover_hash,8);
    if(!memcmp(cover2,"\0\0\0\0\0\0\0\0",8))cover2[7]=1;
    cover2[8]=img.meta.width>>8;cover2[9]=img.meta.width;
    cover2[10]=img.meta.height>>8;cover2[11]=img.meta.height;
    u32(cover2+12,img.meta.crc);
    memcpy(cover2+16,img.bytes,img.meta.len);cover2len=img.meta.len+16;
   }
   pthread_mutex_unlock(&data);
   free(b);
  }
 }
 return NULL;
}
int spotify_init(const char *w,const char *c){
 if(strlen(w)>=sizeof(work)||strlen(c)>=sizeof(conf)||*w!='/'||*c!='/')return -1;
 strcpy(work,w);strcpy(conf,c);umask(077);
 if(setenv("LD_LIBRARY_PATH",conf,1))return -1;
 char path[240];size_t n;unsigned char *s;
 filepath(path,sizeof(path),conf,"client");s=readfile(path,64,&n);if(!s)return -1;
 s[strcspn((char*)s,"\r\n")]=0;
 int ok=strlen((char*)s)==32&&strspn((char*)s,"0123456789abcdef")==32;
 if(ok)strcpy(client,(char*)s);
 free(s);if(!ok)return -1;
 filepath(path,sizeof(path),conf,"refresh");s=readfile(path,4095,&n);if(!s)return -1;
 s[strcspn((char*)s,"\r\n")]=0;ok=safe_token((char*)s);
 if(ok)strcpy(refresh,(char*)s);
 free(s);if(!ok)return -1;
 pthread_t th;return pthread_create(&th,NULL,worker,NULL);
}
int spotify_handle(const char *route,char action,unsigned char *body,size_t *len){
 time_t now=time(NULL);*len=0;
 int is_snap=!strcmp(route,"snapshot")||!strcmp(route,"snapshot-v2");
 int v2=!strcmp(route,"snapshot-v2")||!strcmp(route,"cover-v2");
 if(is_snap||!strcmp(route,"cover")||v2){
  if(pthread_mutex_trylock(&data))return 503;
  if(is_snap&&now-requested>=3){requested=now;pending=1;pthread_cond_signal(&demand);}
  if(now-refreshed<=15){
   if(is_snap&&snaplen){
    *len=snaplen;memcpy(body,snapshot,*len);
    if(v2){body[0]=2;memset(body+*len,0,8);if(cover2len)memcpy(body+*len,cover2,8);*len+=8;}
   }else if(!is_snap){
    *len=v2?cover2len:coverlen;if(*len)memcpy(body,v2?cover2:cover,*len);
   }
  }
  pthread_mutex_unlock(&data);return *len?200:is_snap?503:404;
 }
 if(strcmp(route,"control")||action<'1'||action>'3')return 400;
 if(pthread_mutex_trylock(&controls))return 409;
 if(pthread_mutex_trylock(&data)){pthread_mutex_unlock(&controls);return 503;}
 if(!*device||!*access_token||now-refreshed>15||now==last_control||!(snapshot[2]&(1u<<(action-'1')))){
  pthread_mutex_unlock(&data);pthread_mutex_unlock(&controls);return 409;
 }
 char url[260],token[4096];strcpy(token,access_token);
 const char *path=action=='1'?"previous":action=='3'?"next":snapshot[1]==1?"pause":"play";
 snprintf(url,sizeof(url),API "/%s?device_id=%s",path,device);last_control=now;pthread_mutex_unlock(&data);
 unsigned char *response=NULL;size_t n=0;int status=fetch(action=='2'?"PUT":"POST",url,token,NULL,&response,&n,4096);free(response);
 pthread_mutex_lock(&data);if(status==401)expires=0;if(status==429)backoff=time(NULL)+45;
 pending=1;pthread_cond_signal(&demand);pthread_mutex_unlock(&data);pthread_mutex_unlock(&controls);
 return status==204||status==200?200:503;
}
