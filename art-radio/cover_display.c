#include "cover_display.h"
#include "cover_codec.h"

int ca_display_prepare(ca_display_pixels *out,const ca_image *im,uint64_t key){
 if(!out)return -1;
 if(!key||!im||im->meta.key!=key){out->key=0;out->edge=0;return 0;}
 if(out->key==key&&out->edge)return 1;
 out->key=0;out->edge=0;
 if(im->meta.width>CA_DISPLAY_MAX||ca_decode_rgb565(im,out->pixels,CA_DISPLAY_MAX)<0)return -1;
 out->edge=im->meta.width;out->key=key;return 1;
}
int ca_display_blit(const ca_display_pixels *art,uint64_t key,
                    uint16_t *fb,size_t stride,unsigned width,unsigned height,
                    unsigned left,unsigned top,unsigned box){
 if(!art||!key||art->key!=key||!art->edge)return 0;
 if(!fb||art->edge>CA_DISPLAY_MAX||!width||!height||stride<width||
    !box||left>=width||top>=height||box>width-left||box>height-top||
    stride>SIZE_MAX/height/sizeof(*fb))return -1;
 unsigned n=art->edge<box?art->edge:box;
 unsigned x0=left+(box-n)/2,y0=top+(box-n)/2;
 for(unsigned y=0;y<n;y++){
  unsigned sy=y*art->edge/n;
  uint16_t *dest=fb+(size_t)(y0+y)*stride+x0;
  const uint16_t *src=art->pixels+(size_t)sy*CA_DISPLAY_MAX;
  for(unsigned x=0;x<n;x++)dest[x]=src[x*art->edge/n];
 }
 return 1;
}
