#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#define STBI_ONLY_JPEG
#define STBI_NO_SIMD
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 640
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define EDGE 80
#define CAP 2048
typedef struct {unsigned char v[3];} RGB;
typedef struct { int lo,hi,axis; uint32_t score; } Box;
static void u32(unsigned char *p,uint32_t n){p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
static size_t chunk(unsigned char *out,const char *name,const unsigned char *data,size_t n){
 u32(out,(uint32_t)n);memcpy(out+4,name,4);if(n)memcpy(out+8,data,n);
 u32(out+8+n,(uint32_t)crc32(0,out+4,(uInt)n+4));return n+12;
}
static int cmp0(const void *a,const void *b){return ((const RGB*)a)->v[0]-((const RGB*)b)->v[0];}
static int cmp1(const void *a,const void *b){return ((const RGB*)a)->v[1]-((const RGB*)b)->v[1];}
static int cmp2(const void *a,const void *b){return ((const RGB*)a)->v[2]-((const RGB*)b)->v[2];}
static void stats(Box *b,const RGB *p){
 unsigned lo[3]={255,255,255},hi[3]={0,0,0};
 for(int i=b->lo;i<b->hi;i++)for(int j=0;j<3;j++){unsigned v=p[i].v[j];if(v<lo[j])lo[j]=v;if(v>hi[j])hi[j]=v;}
 unsigned spread[3]={2*(hi[0]-lo[0]),3*(hi[1]-lo[1]),2*(hi[2]-lo[2])};
 b->axis=spread[1]>=spread[0]?1:0;if(spread[2]>spread[b->axis])b->axis=2;
 b->score=b->hi-b->lo<2?0:spread[b->axis]*(unsigned)(b->hi-b->lo);
}
static int palette(RGB *scratch,int n,RGB *pal,int want){
 Box boxes[64]={{0,n,0,0}};stats(boxes,scratch);
 int count=1;
 while(count<want){
  int k=0;for(int i=1;i<count;i++)if(boxes[i].score>boxes[k].score)k=i;
  Box *b=&boxes[k];if(!b->score)break;
  int (*cmp[])(const void*,const void*)={cmp0,cmp1,cmp2};
  qsort(&scratch[b->lo],(size_t)(b->hi-b->lo),sizeof(RGB),cmp[b->axis]);
  int mid=(b->lo+b->hi)/2;
  boxes[count]=(Box){mid,b->hi,0,0};b->hi=mid;stats(b,scratch);stats(&boxes[count],scratch);count++;
 }
 for(int k=0;k<count;k++){
  unsigned sums[3]={0,0,0};
  for(int i=boxes[k].lo;i<boxes[k].hi;i++)for(int j=0;j<3;j++)sums[j]+=scratch[i].v[j];
  unsigned m=(unsigned)(boxes[k].hi-boxes[k].lo);
  for(int j=0;j<3;j++)pal[k].v[j]=(sums[j]+m/2)/m;
 }
 return count;
}
static void resize(const unsigned char *rgb,int w,int h,RGB *dst,int n){
 // Every target pixel averages its source footprint; crop only non-square inputs.
 int d=w<h?w:h,xoff=(w-d)/2,yoff=(h-d)/2;
 for(int y=0;y<n;y++)for(int x=0;x<n;x++){
  int x0=x*d/n,x1=(x+1)*d/n,y0=y*d/n,y1=(y+1)*d/n;
  if(x1<=x0)x1=x0+1;
  if(y1<=y0)y1=y0+1;
  unsigned count=(unsigned)((x1-x0)*(y1-y0)), sums[3]={0,0,0};
  for(int v=y0;v<y1;v++)for(int u=x0;u<x1;u++){
   const unsigned char *p=rgb+((size_t)(yoff+v)*w+xoff+u)*3;
   for(int i=0;i<3;i++)sums[i]+=p[i];
  }
  for(int i=0;i<3;i++)dst[y*n+x].v[i]=(sums[i]+count/2)/count;
 }
}
static int nearest(const RGB *px,const RGB *pal,int count){
 int best=2147483647,which=0;
 for(int k=0;k<count;k++){
  int r=(int)px->v[0]-pal[k].v[0],g=(int)px->v[1]-pal[k].v[1],b=(int)px->v[2]-pal[k].v[2];
  int err=2*r*r+3*g*g+b*b;if(err<best){best=err;which=k;if(!err)break;}
 }
 return which;
}
size_t make_cover(const unsigned char *jpeg,size_t length,unsigned char *out){
 int w,h,c;if(length>125000||!length||!out)return 0;
 unsigned char *rgb=stbi_load_from_memory(jpeg,(int)length,&w,&h,&c,3);
 if(!rgb)return 0;
 RGB *base=malloc(2*EDGE*EDGE*sizeof(RGB));unsigned char *rows=malloc(EDGE*(EDGE+1));
 if(!base||!rows){free(base);free(rows);stbi_image_free(rgb);return 0;}
 RGB pal[64];unsigned char zipped[CAP];size_t result=0;
 const int modes[][2]={{80,64},{80,48},{80,32},{80,16},{72,48},{72,32},{72,16},{64,64},{64,32},{64,16},{56,48},{56,16},{48,32},{48,16},{40,16}};
 int old=0;
 for(size_t k=0;k<sizeof(modes)/sizeof(*modes);k++){
  int n=modes[k][0],want=modes[k][1],count=n*n;
  if(n!=old){resize(rgb,w,h,base,n);old=n;}
  RGB *scratch=base+EDGE*EDGE;memcpy(scratch,base,(size_t)count*sizeof(RGB));
  int nc=palette(scratch,count,pal,want),bits=nc<=16?4:8,span=1+(n*bits+7)/8;
  memset(rows,0,(size_t)(n*span));
  for(int y=0;y<n;y++)for(int x=0;x<n;x++){
   int px=nearest(&base[y*n+x],pal,nc);
   if(bits==8)rows[y*span+x+1]=(unsigned char)px;
   else rows[y*span+x/2+1]|=(unsigned char)(px<<(x%2?0:4));
  }
  uLongf z=(uLongf)(CAP-69-3*nc);
  if(compress2(zipped,&z,rows,(uLong)(n*span),Z_BEST_COMPRESSION)!=Z_OK)continue;
  unsigned char ihdr[13]={0,0,0,0,0,0,0,0,0,3,0,0,0};
  ihdr[3]=(unsigned char)n;ihdr[7]=(unsigned char)n;ihdr[8]=(unsigned char)bits;
  memcpy(out,"\x89PNG\r\n\x1a\n",8);
  size_t p=8;p+=chunk(out+p,"IHDR",ihdr,sizeof(ihdr));p+=chunk(out+p,"PLTE",(const unsigned char*)pal,3*(size_t)nc);
  p+=chunk(out+p,"IDAT",zipped,(size_t)z);p+=chunk(out+p,"IEND",NULL,0);result=p;break;
 }
 free(rows);free(base);stbi_image_free(rgb);return result;
}
