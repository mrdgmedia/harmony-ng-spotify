#ifndef MUSIC_NATIVE_H
#define MUSIC_NATIVE_H
#include "rf_proto.h"
void music_hub_start(void);
void music_hub_prioritize(void);
int music_hub_receive(const rf_frame_t *);
int music_remote_enabled(void);
int music_ha_enabled(void);
void music_ha_open(void);
int music_remote_receive(const rf_frame_t *);
void music_remote_open(void);
void music_remote_back(void);
int music_remote_fd(void);
void music_remote_tick(uint64_t now);
void music_remote_tap(int,int);
void music_remote_render(void);
#endif
