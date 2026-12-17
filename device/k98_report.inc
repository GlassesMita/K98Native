/* K98 wired 627 x 188 keyboard geometry. */
typedef struct { U16 slot,x2,y2; } Led;
static const Led layout[] = {
#include "k98_layout.inc"
};
enum { LEDS=sizeof(layout)/sizeof(layout[0]), REPORT=520, START=8, END=386 };
_Static_assert(LEDS==101,"Unexpected K98 map");
typedef struct { U8 bytes[REPORT]; } Frame;
static const U8 rgb_header[]={6,8,0,0,1,0,0x7a,1};

static void clear_bytes(volatile void *dst,U32 n) {
    volatile U8 *bytes=(volatile U8*)dst;
    for(U32 i=0;i<n;i++) bytes[i]=0;
}
static void copy_bytes(volatile void *dst,const void *src,U32 n) {
    volatile U8 *bytes=(volatile U8*)dst;
    const U8 *in=(const U8*)src;
    for(U32 i=0;i<n;i++) bytes[i]=in[i];
}
static int same(const U8 *a,const U8 *b,U32 n) {
    for(U32 i=0;i<n;i++) if(a[i]!=b[i]) return 0;
    return 1;
}
static void blank(Frame *f) {
    clear_bytes(f,sizeof(*f));
    copy_bytes(f->bytes,rgb_header,sizeof(rgb_header));
}
static U32 lit_count(const Frame *f) {
    U32 lit=0;
    for(U32 i=0;i<LEDS;i++) {
        const U8 *p=&f->bytes[START+3*layout[i].slot];
        if(p[0]|p[1]|p[2]) lit++;
    }
    return lit;
}

/* Match the original plugin's iCUE color sampling: map each key center
   to floor(normalized_position * dimension), clamped to the image. */
static int map_frame(Frame *f,const U8 *pixels,U32 w,U32 h,U32 pitch,U32 format) {
    U32 bpp=(format&2)?4:3;
    if(!pixels || format>7 || w<1 || h<1 || w>16384 || h>16384) return 0;
    if(!pitch) pitch=w*bpp;
    if(pitch<w*bpp || pitch>(1u<<20)) return 0;
    blank(f);
    for(U32 i=0;i<LEDS;i++) {
        U32 x=layout[i].x2*w/(2*627),y=layout[i].y2*h/(2*188);
        if(x>=w) x=w-1;
        if(y>=h) y=h-1;
        if(format&K98_FLIP_Y) y=h-1-y;
        const U8 *p=pixels+(U64)y*pitch+x*bpp;
        U8 *out=&f->bytes[START+3*layout[i].slot];
        out[0]=p[(format&1)?2:0];
        out[1]=p[1];
        out[2]=p[(format&1)?0:2];
    }
    return 1;
}

/* Timing policy from 2.1. Quiet keys get up to 15 FPS, typing keeps the
   keepalive stream at 10 FPS. Always leave 52 ms after the previous transfer. */
static U32 interval_ms(U32 idle,int unchanged) {
    return idle<650 || unchanged ? 100u : 67u;
}
static I64 next_send(I64 last_start,I64 last_end,U32 idle,int unchanged) {
    I64 a=last_start+1000*interval_ms(idle,unchanged),b=last_end+52000;
    return a>b?a:b;
}
typedef struct {
    Frame rendered;
    I64 first_black;
    int valid;
    U32 previous_id;
} Filter;
static void reset_filter(Filter *g) {
    g->first_black=-1;
    g->valid=0;
    g->previous_id=0;
    blank(&g->rendered);
}
static void render(Filter *g,const Frame *incoming,U32 id,U32 lit,I64 now) {
    if(!lit && g->valid) {
        if(g->first_black<0) g->first_black=now;
        if(now-g->first_black<120000) return;
    } else {
        g->first_black=-1;
    }
    /* Use the same one-tick smoothing as 2.1, except for a sustained full
       blackout. At 60 Hz, settle on the new color after one intermediate tick. */
    int blend=g->valid && lit && g->previous_id!=id;
    for(U32 i=START;i<END;i++) {
        U32 v=incoming->bytes[i];
        if(blend) v=(v+g->rendered.bytes[i]+1)/2;
        g->rendered.bytes[i]=(U8)v;
    }
    g->previous_id=id;
    g->valid=lit!=0;
}
