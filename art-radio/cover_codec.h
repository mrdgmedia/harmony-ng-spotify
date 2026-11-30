#ifndef COVER_CODEC_H
#define COVER_CODEC_H
#include "cover_radio.h"
int ca_encode_jpeg(const void*,size_t,ca_image*);
int ca_decode_rgb565(const ca_image*,uint16_t*,size_t);
int ca_validate_image(void*,const ca_image*);
#endif
