#ifndef MUSIC_HA_H
#define MUSIC_HA_H
#include <stddef.h>
#include <stdint.h>
enum {HA_PAGE=6,HA_NAME=28,HA_COUNT=400,HA_ROW=38,HA_PACKET=8+HA_ROW*HA_PAGE+2};
typedef struct { uint8_t state,token[8]; char name[HA_NAME+1]; } ha_row;
typedef struct { unsigned total,page,count; uint8_t truncated; ha_row rows[HA_PAGE]; } ha_page;
int ha_provider_page(const unsigned char *,size_t,unsigned,ha_page *);
int ha_page_encode(const ha_page *,uint8_t *,size_t);
int ha_page_decode(const uint8_t *,size_t,ha_page *);
#endif
