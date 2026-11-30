#include "cover_codec.h"
#include <string.h>
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_ONLY_JPEG
#define STBI_MAX_DIMENSIONS 640
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

enum { CA_DEFAULT_BUDGET=3200 };
typedef struct {unsigned char *p;size_t used;int overflow;} sink;
static void append(void *ctx,void *value,int n){
 sink *s=ctx;if(n<0||s->overflow||(size_t)n>CA_DEFAULT_BUDGET-s->used){s->overflow=1;return;}
 memcpy(s->p+s->used,value,(size_t)n);s->used+=(size_t)n;
}
static void area(const unsigned char *rgb,int w,int h,unsigned char *dst,int n){
 int d=w<h?w:h,xoff=(w-d)/2,yoff=(h-d)/2;
 for(int y=0;y<n;y++)for(int x=0;x<n;x++){
  int x0=x*d/n,x1=(x+1)*d/n,y0=y*d/n,y1=(y+1)*d/n;
  if(x1<=x0)x1=x0+1;
  if(y1<=y0)y1=y0+1;
  unsigned count=(unsigned)((x1-x0)*(y1-y0)), rgb_sum[3]={0,0,0};
  for(int v=y0;v<y1;v++)for(int u=x0;u<x1;u++){
   const unsigned char *p=rgb+((size_t)(yoff+v)*w+xoff+u)*3;
   for(int i=0;i<3;i++)rgb_sum[i]+=p[i];
  }
  for(int i=0;i<3;i++)dst[((size_t)y*n+x)*3+i]=(unsigned char)((rgb_sum[i]+count/2)/count);
 }
}
int ca_encode_jpeg(const void *data,size_t len,ca_image *out){
 if(!out||!data||len<2||len>180000)return -1;
 out->meta=(ca_meta){0};int w,h,c;
 if(!stbi_info_from_memory(data,(int)len,&w,&h,&c)||w<40||h<40||w>640||h>640)return -1;
 unsigned char *rgb=stbi_load_from_memory(data,(int)len,&w,&h,&c,3);
 if(!rgb)return -1;
 unsigned char *dst=malloc(160u*160*3);
 if(!dst){stbi_image_free(rgb);return -1;}
 int d=w<h?w:h, last=0;
 const int edges[]={128,112,96,80,64,48,40};
 const int q[]={83,77,70};
 for(size_t k=0;k<sizeof(edges)/sizeof(*edges);k++){
  int n=edges[k];if(n>d||n==last)continue;
  area(rgb,w,h,dst,n);last=n;
  for(size_t j=0;j<sizeof(q)/sizeof(*q);j++){
   sink s={out->bytes,0,0};
   if(stbi_write_jpg_to_func(append,&s,n,n,3,dst,q[j])&&!s.overflow&&s.used){
    out->meta.len=(uint16_t)s.used;out->meta.width=(uint16_t)n;out->meta.height=(uint16_t)n;
    out->meta.crc=ca_crc(out->bytes,s.used);
    /* Cache identity supplied by caller from the album CDN content identity and rendition profile. */
    free(dst);stbi_image_free(rgb);return 0;
   }
  }
 }
 free(dst);stbi_image_free(rgb);return -1;
}
static unsigned char *pixels(const ca_image *in){
 int w,h,c;
 if(!in||in->meta.len<2||in->meta.len>CA_CAP||in->meta.width<40||
    in->meta.width!=in->meta.height||in->meta.width>160||
    in->bytes[0]!=0xff||in->bytes[1]!=0xd8||
    !stbi_info_from_memory(in->bytes,in->meta.len,&w,&h,&c)||w!=in->meta.width||h!=in->meta.height)return NULL;
 return stbi_load_from_memory(in->bytes,in->meta.len,&w,&h,&c,3);
}
int ca_decode_rgb565(const ca_image *in,uint16_t *out,size_t stride){
 if(!out||!in||stride<in->meta.width)return -1;
 unsigned char *p=pixels(in);if(!p)return -1;
 unsigned n=in->meta.width;
 for(unsigned y=0;y<n;y++)for(unsigned x=0;x<n;x++){
  const unsigned char *v=p+((size_t)y*n+x)*3;
  out[y*stride+x]=(uint16_t)((v[0]>>3)<<11|(v[1]>>2)<<5|(v[2]>>3));
 }
 stbi_image_free(p);return 0;
}
int ca_validate_image(void *ignored,const ca_image *in){
 (void)ignored;unsigned char *p=pixels(in);if(!p)return 0;stbi_image_free(p);return 1;
}
