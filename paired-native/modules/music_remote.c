#include "music_native.h"
#include "music_frame.h"
#include "music_ha.h"
#include "cover_touch_view.h"
#include "cover_codec.h"
#include "remote_ui.h"
#include "remote_fb.h"
#include "remote_rf.h"
#include "remote_rf_ota.h"
#include <stdio.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>

static struct np_receiver rx;
static ca_touch_session cover;
static uint16_t seq;
static uint16_t requested;
static uint64_t next_poll;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
enum { MUSIC_INBOX=64 };
static rf_frame_t inbox[MUSIC_INBOX];
static int eventfd[2]={-1,-1};
static unsigned head,len;
static int opt=-1;
static unsigned current_slot;
static int open_view;
static ha_page ha;
static unsigned wanted_page, ha_pos, ha_size;
static uint64_t ha_at, next_repaint;
static uint8_t ha_buf[HA_PACKET];
static int opt_ha=-1;
static uint64_t fast_until,test_until;
static int test_started,test_screen_set;
static int fast_opt=-1;
static void fast_end(int stock_busy){
 if(!fast_until)return;
 fast_until=0;
 if(!stock_busy)remote_rf_set_power_mode(RF_PM_ACTIVE);
}
static void fast_begin(uint64_t now){
 if(fast_opt<0)fast_opt=access("/data/harmony_spotify_fast_enabled",F_OK)==0;
 if(!fast_opt||fast_until||g_is_syncing_config||g_is_ota_updating)return;
 remote_rf_set_power_mode(RF_PM_TRANSFER);
 fast_until=now+8500;
}
static void test_start(uint64_t now){
 /* Temporary diagnostic opens Spotify without sending a playback command. */
 if(test_started||!g_screen_on||g_remote_slot<1||!music_remote_enabled()||
    g_is_syncing_config||g_is_ota_updating)return;
 if(access("/data/harmony_spotify_test_once",F_OK)!=0)return;
 test_started=1;
 unlink("/data/harmony_spotify_test_once");
 test_until=now+9000;test_screen_set=1;
 music_remote_open();
}

int music_ha_enabled(void){
 #ifdef MUSIC_HOST_TEST
 opt_ha=1;
 #endif
 if(opt_ha<0)opt_ha=access("/data/harmony_ha_inventory_enabled",F_OK)==0;
 return opt_ha&&is_remote_paired();
}

int music_remote_fd(void){
 if(eventfd[0]<0){
  pthread_mutex_lock(&lock);
  if(eventfd[0]<0 && pipe(eventfd)==0){
   for(unsigned i=0;i<2;i++){fcntl(eventfd[i],F_SETFL,O_NONBLOCK);fcntl(eventfd[i],F_SETFD,FD_CLOEXEC);}
  }
  pthread_mutex_unlock(&lock);
 }
 return eventfd[0];
}
int music_remote_enabled(void){
 #ifdef MUSIC_HOST_TEST
 opt=1;
 #endif
 if(opt<0)opt=(access("/data/harmony_spotify_pair_enabled",F_OK)==0);
 return opt&&is_remote_paired();
}
int music_remote_receive(const rf_frame_t *f){
 if(f->msg_type!=CA_RF_TYPE)return 0;
 pthread_mutex_lock(&lock);
 if(open_view&&current_slot==f->dev_slot&&len<MUSIC_INBOX){
  inbox[(head+len)%MUSIC_INBOX]=*f;
  if(!len&&eventfd[1]>=0){uint8_t b=1;ssize_t ignored=write(eventfd[1],&b,1);(void)ignored;}
  len++;
 }
 pthread_mutex_unlock(&lock);
 return 1;
}
static int tx(void *unused,rf_frame_t *f){(void)unused;return rf_send_frame(f);}
static uint16_t next(void){seq++;if(!seq)seq++;return seq;}
static void send(unsigned op,uint16_t id,unsigned argument){
 rf_frame_t f;
 music_frame(&f,(uint8_t)g_remote_slot,++g_tx_seq,op,id,argument,0,NULL,0);
 rf_send_frame(&f);
}
void music_remote_open(void){
 if(!music_remote_enabled())return;
 memset(&rx,0,sizeof(rx));cover.tx=tx;cover.rx.image_ok=ca_validate_image;
 ca_view_invalidate_cover();
 next_poll=0;requested=0;
 pthread_mutex_lock(&lock);open_view=1;current_slot=g_remote_slot;head=len=0;pthread_mutex_unlock(&lock);
 g_current_view=VIEW_SPOTIFY;g_screen_dirty=true;
}
void music_ha_open(void){
 if(!music_ha_enabled())return;
 memset(&ha,0,sizeof(ha));ha_at=0;wanted_page=ha_pos=ha_size=requested=0;next_poll=0;
 pthread_mutex_lock(&lock);open_view=1;current_slot=g_remote_slot;head=len=0;pthread_mutex_unlock(&lock);
 g_current_view=VIEW_HA_CONTROLS;g_screen_dirty=true;
}
void music_remote_back(void){
 fast_end(g_is_syncing_config||g_is_ota_updating);
 pthread_mutex_lock(&lock);open_view=0;head=len=0;pthread_mutex_unlock(&lock);
 ca_touch_select(&cover,0,0,0,get_monotonic_ms());ca_view_invalidate_cover();
 g_current_view=VIEW_DEVICE_BROWSER;g_screen_dirty=true;
}
void music_remote_tick(uint64_t now){
 if(!test_started)test_start(now);
 int busy=g_is_syncing_config||g_is_ota_updating;
 if(fast_until&&(now>=fast_until||!g_screen_on||g_current_view!=VIEW_SPOTIFY||busy))
  fast_end(busy);
 if(test_screen_set&&now>=test_until){test_screen_set=0;if(g_current_view==VIEW_SPOTIFY)music_remote_back();}

 int is_ha=g_current_view==VIEW_HA_CONTROLS;
 int visible=(is_ha||g_current_view==VIEW_SPOTIFY)&&g_screen_on;
 pthread_mutex_lock(&lock);open_view=visible;current_slot=g_remote_slot;
 if(eventfd[0]>=0){
  uint8_t b[16];while(read(eventfd[0],b,sizeof(b))>0){}
 }
 if(!visible){head=len=0;pthread_mutex_unlock(&lock);ca_touch_select(&cover,0,0,0,now);next_poll=0;return;}
 if(g_is_ota_updating||g_is_syncing_config){head=len=0;pthread_mutex_unlock(&lock);ca_touch_tick(&cover,now,1);return;}
 rf_frame_t work[MUSIC_INBOX];unsigned n=len;
 for(unsigned i=0;i<n;i++)work[i]=inbox[(head+i)%MUSIC_INBOX];
 head=len=0;pthread_mutex_unlock(&lock);
 for(unsigned i=0;i<n;i++){
  rf_frame_t *f=&work[i];
  if(is_ha){
   if(music_op(f,g_remote_slot)!=MUSIC_HA_DATA||music_id(f)!=requested||f->payload[4])continue;
   unsigned ix=f->payload[2],sz=f->payload[3];
   if(!ix){ha_pos=0;ha_size=sz;}
   if(sz<10||sz>HA_PACKET||sz!=ha_size||ix*MUSIC_BLOCK!=ha_pos||ha_pos>=sz)continue;
   unsigned count=sz-ha_pos;if(count>MUSIC_BLOCK)count=MUSIC_BLOCK;
   memcpy(ha_buf+ha_pos,f->payload+5,count);ha_pos+=count;
   if(ha_pos==ha_size){
    ha_page page;
    if(ha_page_decode(ha_buf,ha_size,&page)==0&&page.page==wanted_page){
     ha=page;ha_at=now;g_screen_dirty=true;
    }
   }
  }else if(music_op(f,g_remote_slot)==MUSIC_META_DATA){
   if(music_feed(&rx,f,requested,now)){
    uint64_t key=rx.current.cover_key;
    if(key!=cover.rx.wanted||(!cover.id&&key&&!ca_display(&cover.rx)))
     ca_touch_select(&cover,g_remote_slot,key,next(),now);
    g_screen_dirty=true;
   }
  }else if(ca_touch_frame(&cover,f,now)&&(f->flags>>4)==CA_COMMIT){
   g_screen_dirty=true;
   if(ca_display(&cover.rx)){
    printf("[spotify-radio] verified image displayed bytes=%u\n",ca_display(&cover.rx)->meta.len);fflush(stdout);
    fast_end(0);
   }
  }
 }
 if(is_ha){
  if(now>=next_poll){requested=next();ha_pos=ha_size=0;send(MUSIC_HA_REQ,requested,wanted_page);next_poll=now+2500;}
  if(ha_at&&now-ha_at>=10000){ha_at=0;wanted_page=0;next_poll=0;g_screen_dirty=true;}
  return;
 }
 ca_touch_tick(&cover,now,0);
 if(np_live(&rx,now)&&cover.id){
  if(!cover.requested)fast_begin(now);
  ca_touch_request(&cover,now,1);
 }
 if(now>=next_repaint){next_repaint=now+1000;g_screen_dirty=true;}
 if(now>=next_poll){
  if(!requested)fast_begin(now);
  rx.collecting=false;requested=next();send(MUSIC_META_REQ,requested,0);next_poll=now+1500;
 }
}
void music_remote_tap(int x,int y){
 if(g_current_view==VIEW_HA_CONTROLS){
  if(x<48&&y>=35&&y<73){music_remote_back();return;}
  if(y>=273&&y<319){
   unsigned page=wanted_page;
   if(x<120&&page)page--;
   else if(x>=120&&(page+1)*HA_PAGE<ha.total)page++;
   if(page!=wanted_page){wanted_page=page;ha_at=0;next_poll=0;g_screen_dirty=true;}
  }else if(ha_at&&ha.page==wanted_page&&y>=71&&y<71+32*(int)ha.count){
   unsigned row=(unsigned)(y-71)/32;
   if(ha.rows[row].state){
    rf_frame_t f;
    music_frame(&f,(uint8_t)g_remote_slot,++g_tx_seq,MUSIC_HA_CONTROL,next(),0,0,ha.rows[row].token,8);
    rf_send_frame(&f);ha.rows[row].state=0;next_poll=0;g_screen_dirty=true;
   }
  }
  return;
 }
 enum np_action action=np_tap(&rx,get_monotonic_ms(),x,y);
 if(action==NP_BACK){music_remote_back();return;}
 if(action>=NP_PREVIOUS&&action<=NP_NEXT)send(MUSIC_CONTROL,next(),(unsigned)action);
}
static void rect(void *p,int x,int y,int w,int h,uint16_t c){
 (void)p;fb_fill_rect(x,y,w,h,c);
}
static void label(void *p,int x,int y,int w,bool bold,uint16_t c,const char *s){
 (void)p;char out[96];const font_aa_t *font=bold?&g_font_title:&g_font_main;
 fb_draw_text_aa(x,y,fb_fit_text_aa(out,sizeof(out),s,font,w),c,font);
}
static bool art(void *p,uint32_t legacy,int x,int y,int size){
 (void)p;(void)legacy;return ca_view_draw_cover(&cover,rx.current.cover_key,x,y,size)==1;
}
void music_remote_render(void){
 if(g_current_view==VIEW_HA_CONTROLS){
  label(NULL,8,47,36,false,RGB_WHITE,"Back");
  label(NULL,55,46,172,true,RGB_CYAN,"Home Assistant");
  if(!ha_at){label(NULL,16,88,210,false,RGB_WHITE,"Loading devices...");return;}
  if(!ha.count)label(NULL,16,88,210,false,RGB_WHITE,"No devices");
  for(unsigned i=0;i<ha.count;i++){
   int y=71+32*i;
   fb_fill_rect(7,y,226,28,RGB_CARD);
   label(NULL,12,y+6,164,false,RGB_WHITE,ha.rows[i].name);
   if(ha.rows[i].state)label(NULL,186,y+6,37,false,RGB_CYAN,ha.rows[i].state==2?"On":"Off");
  }
  if(wanted_page)label(NULL,16,279,90,false,RGB_WHITE,"Previous");
  if((wanted_page+1)*HA_PAGE<ha.total)label(NULL,176,279,52,false,RGB_WHITE,"Next");
  return;
 }
 const struct np_painter p={NULL,rect,label,art};
 np_render(&rx,get_monotonic_ms(),&p);
}
