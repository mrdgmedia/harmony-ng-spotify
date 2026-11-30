#define _POSIX_C_SOURCE 200809L
#include "rf_state.h"
#define g_debug_logging remote_debug_logging_only
#include "remote_state.h"
#undef g_debug_logging
#include "music_native.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

volatile bool g_running=true,g_config_push_running,g_pairing_mode,g_screen_dirty,g_is_syncing_config,g_is_ota_updating;
bool g_screen_on=true;
uint8_t g_remote_slot=4,g_tx_seq;
ui_view_t g_current_view=VIEW_DEVICE_BROWSER;
paired_remote_t g_paired_remotes[MAX_PAIRED_REMOTES];
static const font_aa_t font;
theme_t g_theme={.font_main=&font,.font_title=&font};
uint16_t g_backbuffer[FB_WIDTH*FB_HEIGHT];
static pthread_t front;
static unsigned frames,ever_art,art_dropped;
static uint64_t last_art_data;
static char line[100];
void remote_rf_set_power_mode(uint8_t mode){(void)mode;}
bool is_ota_busy(void){return false;}
bool is_remote_paired(void){return true;}
uint64_t get_monotonic_ms(void){
 struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
 return (uint64_t)ts.tv_sec*1000u+ts.tv_nsec/1000000u;
}
void fb_fill_rect(int x,int y,int w,int h,uint16_t v){
 assert(x>=0&&y>=0&&x+w<=FB_WIDTH&&y+h<=FB_HEIGHT);
 for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)g_backbuffer[j*FB_WIDTH+i]=v;
}
const char *fb_fit_text_aa(char *out,size_t n,const char *s,const font_aa_t *f,int max){
 (void)f;(void)max;snprintf(out,n,"%s",s);return out;
}
void fb_draw_text_aa(int x,int y,const char *s,uint16_t c,const font_aa_t*f){
 (void)x;(void)c;(void)f;
 if(y==223||(y==77&&x==12))snprintf(line,sizeof(line),"%s",s);
}
int rf_send_frame(rf_frame_t *f){
 rf_frame_t wire=*f;wire.seq&=15;
 if(pthread_equal(pthread_self(),front))return music_hub_receive(&wire)?0:-1;
 frames++;
 if(wire.msg_type==0x33&&(wire.flags>>4)==2){
  uint64_t now=get_monotonic_ms();
  if(last_art_data&&now-last_art_data<7){art_dropped++;return 0;}
  last_art_data=now;
 }
 return music_remote_receive(&wire)?0:-1;
}
static void step(void){
 const struct timespec wait={0,5000000};
 music_remote_tick(get_monotonic_ms());music_remote_render();
 uint16_t a=g_backbuffer[123*FB_WIDTH+110],b=g_backbuffer[149*FB_WIDTH+126];
 if((a||b)&&a!=b)ever_art=1;
 nanosleep(&wait,NULL);
}
int main(int argc,char **argv){
 assert(argc==2);int ha=atoi(argv[1]);
 front=pthread_self();g_paired_remotes[3].active=true;
 assert(music_remote_enabled()&&music_ha_enabled()&&music_remote_fd()>=0);
 music_hub_start();music_remote_open();
 uint64_t stop=get_monotonic_ms()+12000;
 while(get_monotonic_ms()<stop&&!ever_art)step();
 assert(ever_art&&strstr(line,"Álbum")&&!art_dropped);
 music_remote_tap(110,287);
 stop=get_monotonic_ms()+200;while(get_monotonic_ms()<stop)step();
 music_remote_back();assert(g_current_view==VIEW_DEVICE_BROWSER);
 if(ha){
  music_ha_open();stop=get_monotonic_ms()+5000;
  while(get_monotonic_ms()<stop&&!strstr(line,"Example"))step();
  assert(strstr(line,"Example"));music_remote_tap(100,84);
  stop=get_monotonic_ms()+500;while(get_monotonic_ms()<stop)step();
  music_remote_back();
 }
 g_running=false;
 const struct timespec end={0,250000000};nanosleep(&end,NULL);
 printf("Native Harmony dispatch exercised Spotify cover/control%s.\n",ha?" and HA inventory/control":"");
 return 0;
}
