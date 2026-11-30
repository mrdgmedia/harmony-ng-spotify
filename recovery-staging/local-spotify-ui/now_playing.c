#include "now_playing.h"
#include <string.h>

#define NP_COLOR(r,g,b) ((uint16_t)((((r)&248) << 8) | (((g)&252) << 3) | ((b)>>3)))
#define MINT NP_COLOR(163,239,179)
#define INK NP_COLOR(20,40,28)
#define WHITE NP_COLOR(244,247,245)
#define MUTED NP_COLOR(187,204,192)
#define DISABLED NP_COLOR(111,133,119)
#define FRAME NP_COLOR(34,51,42)

static uint32_t get32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24) | ((uint32_t)p[1]<<16) | ((uint32_t)p[2]<<8) | p[3];
}
static void put32(uint8_t *p, uint32_t x) {
    p[0]=(uint8_t)(x>>24); p[1]=(uint8_t)(x>>16); p[2]=(uint8_t)(x>>8); p[3]=(uint8_t)x;
}
static size_t bounded(const char *s, size_t cap) {
    size_t n=0; while (n<cap && s[n]) ++n; return n;
}
static bool valid_text(const uint8_t *s, size_t n) {
    for (size_t i=0;i<n;) {
        uint8_t c=s[i++];
        if (c<32 || c==127) return false;
        if (c<128) continue;
        unsigned left= c>=0xc2 && c<=0xdf ? 1u : c<=0xef && c>=0xe0 ? 2u : c<=0xf4 && c>=0xf0 ? 3u : 0u;
        if (!left || n-i<left) return false;
        const uint8_t d=s[i];
        if ((c==0xe0 && d<0xa0)||(c==0xed && d>0x9f)||(c==0xf0 && d<0x90)||(c==0xf4 && d>0x8f)) return false;
        while (left--) if ((s[i++]&0xc0)!=0x80) return false;
    }
    return true;
}
static bool valid_values(unsigned state, unsigned flags, uint32_t position, uint32_t duration) {
    return state<=NP_OFFLINE && !(flags & ~7u) && duration<=86400000u && position<=duration;
}
size_t np_encode(const struct np_snapshot *s, uint8_t *out, size_t cap) {
    size_t t,a,d;
    if (!s || !out || !valid_values((unsigned)s->state,s->controls,s->position_ms,s->duration_ms)) return 0;
    t=bounded(s->title,sizeof(s->title)); a=bounded(s->artist,sizeof(s->artist)); d=bounded(s->source,sizeof(s->source));
    if (t>=sizeof(s->title)||a>=sizeof(s->artist)||d>=sizeof(s->source)||cap<18+t+a+d||
        !valid_text((const uint8_t *)s->title,t)||!valid_text((const uint8_t *)s->artist,a)||!valid_text((const uint8_t *)s->source,d)) return 0;
    out[0]=1; out[1]=(uint8_t)s->state; out[2]=s->controls;
    put32(out+3,s->position_ms); put32(out+7,s->duration_ms); put32(out+11,s->artwork_id);
    out[15]=(uint8_t)t; out[16]=(uint8_t)a; out[17]=(uint8_t)d;
    memcpy(out+18,s->title,t); memcpy(out+18+t,s->artist,a); memcpy(out+18+t+a,s->source,d);
    return 18+t+a+d;
}
uint16_t np_crc(const void *bytes,size_t n) {
    const uint8_t *p=bytes; uint16_t crc=0xffff;
    for(size_t i=0;i<n;i++){ crc^=(uint16_t)((uint16_t)p[i]<<8); for(unsigned j=0;j<8;j++) crc=(uint16_t)((crc<<1)^((crc&0x8000)?0x1021:0)); }
    return crc;
}
bool np_begin(struct np_receiver *r,uint16_t id,unsigned total) {
    if(!r || total<18 || total>NP_BODY_MAX) return false;
    r->id=id; r->size=(uint8_t)total; r->chunks=(uint8_t)((total+NP_CHUNK-1)/NP_CHUNK);
    r->received=0; r->collecting=true; return true;
}
bool np_chunk(struct np_receiver *r,uint16_t id,unsigned index,const uint8_t *d,size_t n) {
    if(!r || !r->collecting || r->id!=id || index>=r->chunks || !d) return false;
    size_t at=index*NP_CHUNK, left=r->size-at, expected=left<NP_CHUNK?left:NP_CHUNK;
    if(n!=expected) return false;
    const uint32_t bit=1u<<index;
    if(r->received&bit) {
        if(!memcmp(r->body+at,d,n)) return true;
        r->collecting=false; return false;
    }
    memcpy(r->body+at,d,n); r->received|=bit; return true;
}
bool np_decode(const uint8_t *p,size_t size,struct np_snapshot *out) {
    if (!p || !out || size<18 || (p[0]!=1 && p[0]!=2)) return false;
    unsigned t=p[15],a=p[16],d=p[17],extra=p[0]==2?8:0;
    struct np_snapshot fresh={0};
    if(!valid_values(p[1],p[2],get32(p+3),get32(p+7)) ||
       t>=sizeof(fresh.title)||a>=sizeof(fresh.artist)||d>=sizeof(fresh.source)||18+t+a+d+extra!=size ||
       !valid_text(p+18,t)||!valid_text(p+18+t,a)||!valid_text(p+18+t+a,d)) return false;
    fresh.state=(enum np_state)p[1]; fresh.controls=p[2];
    fresh.position_ms=get32(p+3); fresh.duration_ms=get32(p+7); fresh.artwork_id=get32(p+11);
    if(extra){
        const uint8_t *k=p+size-8;
        fresh.cover_key=((uint64_t)get32(k)<<32)|get32(k+4);
        if(fresh.cover_key && fresh.state!=NP_PLAYING && fresh.state!=NP_PAUSED) return false;
    }
    memcpy(fresh.title,p+18,t); memcpy(fresh.artist,p+18+t,a); memcpy(fresh.source,p+18+t+a,d);
    *out=fresh;
    return true;
}
bool np_commit(struct np_receiver *r,uint16_t id,uint16_t crc,uint64_t now) {
    if(!r || !r->collecting || r->id!=id || r->received!=((1u<<r->chunks)-1u)) return false;
    r->collecting=false;
    struct np_snapshot fresh;
    if(np_crc(r->body,r->size)!=crc || !np_decode(r->body,r->size,&fresh)) return false;
    r->current=fresh; r->valid=true; r->received_ms=now;
    return true;
}
bool np_live(const struct np_receiver *r,uint64_t now) {
    return r&&r->valid&&now>=r->received_ms&&now-r->received_ms<NP_LIVE_MS;
}
static bool active(const struct np_receiver *r,uint64_t now) {
    return np_live(r,now)&&(r->current.state==NP_PLAYING||r->current.state==NP_PAUSED);
}
unsigned np_progress_px(const struct np_receiver *r,uint64_t now,unsigned width) {
    if(!active(r,now)||!r->current.duration_ms) return 0;
    uint64_t p=r->current.position_ms;
    if(r->current.state==NP_PLAYING) p+=now-r->received_ms;
    if(p>r->current.duration_ms) p=r->current.duration_ms;
    return (unsigned)(p*width/r->current.duration_ms);
}
enum np_action np_tap(const struct np_receiver *r,uint64_t now,int x,int y) {
    if(x>=0&&x<48&&y>=35&&y<83) return NP_BACK;
    if(!active(r,now)||y<268||y>=316||x<16||x>=224) return NP_NONE;
    if(x<88) return (r->current.controls&NP_CAN_PREVIOUS)?NP_PREVIOUS:NP_NONE;
    if(x<152) return (r->current.controls&NP_CAN_PLAY_PAUSE)?NP_PLAY_PAUSE:NP_NONE;
    return (r->current.controls&NP_CAN_NEXT)?NP_NEXT:NP_NONE;
}
void np_render(const struct np_receiver *r,uint64_t now,const struct np_painter *p) {
    if(!p||!p->rect||!p->text) return;
    const bool live=np_live(r,now), on=active(r,now), playing=on&&r->current.state==NP_PLAYING;
    const unsigned controls=on?r->current.controls:0;
    p->rect(p->ctx,0,38,240,282,INK);
    p->rect(p->ctx,4,43,34,26,FRAME);
    p->text(p->ctx,8,49,27,false,WHITE,"Back");
    p->text(p->ctx,48,47,184,true,MINT,"Now Playing");
    p->rect(p->ctx,46,73,NP_ART_EDGE,NP_ART_EDGE,FRAME);
    if(!on||(!r->current.artwork_id&&!r->current.cover_key)||!p->art||!p->art(p->ctx,r->current.artwork_id,46,73,NP_ART_EDGE)) {
        p->rect(p->ctx,102,119,36,36,INK);
        p->rect(p->ctx,115,132,10,10,MUTED);
        p->text(p->ctx,79,167,101,false,MUTED,"Spotify");
    }
    p->text(p->ctx,14,223,212,true,WHITE,on&&r->current.title[0]?r->current.title:live&&r->current.state==NP_IDLE?"Nothing playing":"Waiting for Spotify");
    if(on) {
        p->text(p->ctx,14,241,212,false,MUTED,r->current.artist);
        p->text(p->ctx,14,254,212,false,MINT,r->current.source);
    }
    p->rect(p->ctx,14,267,212,3,FRAME);
    p->rect(p->ctx,14,267,(int)np_progress_px(r,now,212),3,MINT);
    p->rect(p->ctx,26,279,51,32,FRAME);
    p->rect(p->ctx,90,275,60,39,controls&NP_CAN_PLAY_PAUSE?MINT:FRAME);
    p->rect(p->ctx,164,279,51,32,FRAME);
    p->text(p->ctx,37,289,34,false,controls&NP_CAN_PREVIOUS?WHITE:DISABLED,"Prev");
    p->text(p->ctx,100,286,47,false,controls&NP_CAN_PLAY_PAUSE?INK:DISABLED,playing?"Pause":"Play");
    p->text(p->ctx,177,289,34,false,controls&NP_CAN_NEXT?WHITE:DISABLED,"Next");
}
