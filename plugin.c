/* Lingbao K98, a native Wallpaper Engine plugin.
   Private x64 interface observed on 2.9.50 and 2.9.74. No code patches or SDK server.
   All host services and pixel pointers are borrowed for the documented lifetime
   below. No worker thread ever calls back into the host. */
#include "device/k98_win.h"
#include "device/k98_device.h"
#ifndef K98_MOCK
#include "device/scene.h"
#include "compat.inc"
#endif
#include "zones_ui.inc"
#define EX __declspec(dllexport)
#define N 32
#define W 80
#define H 10
typedef struct Plugin Plugin;
typedef struct Wall Wall;
typedef struct Output Output;
typedef struct Source Source;
typedef void (*FrameFn)(void*, const U8*, int, int);
typedef struct {
    void (*reserved)(Source*);
    int (*subscribe)(Source*,int,int,FrameFn,void*);
    void (*unsubscribe)(Source*,int);
} SourceTable;
struct Source {const SourceTable *vt;};
typedef struct {
    void (*reserved[3])(Output*);
    void (*write)(Output*,const char*);
} OutTable;
struct Output {const OutTable *vt;};
typedef struct {
    Wall* (*destroy)(Wall*,unsigned);
    void (*release)(Wall*);
    void (*unused)(void*);
    void (*options)(Wall*,Output*);
    void (*settings)(Wall*,const char*);
    void (*web)(void*);
    int (*type)(Wall*);
    void (*activate)(Wall*,U8);
} WallTable;
struct Wall {
    const WallTable *vt;
    Source *source;
    int kind,subscription,enabled;
    char monitor[32];
    int audio;
};
typedef struct {
    Plugin* (*destroy)(Plugin*,unsigned);
    void (*unused)(void*);
    void (*init)(void*);
    void (*release)(Plugin*);
    void (*events)(Plugin*,U8);
    void (*displays)(void*);
    const char* (*name)(Plugin*);
    const char* (*description)(Plugin*);
    const char* (*version)(Plugin*);
    Wall* (*create)(Plugin*,const char*,int,Source*);
    void (*options)(Plugin*,Output*);
    void (*settings)(Plugin*,const char*);
    void (*message)(Plugin*,const char*);
} PluginTable;
struct Plugin { const PluginTable *vt; };
_Static_assert(sizeof(PluginTable)==104 && sizeof(WallTable)==64, "x64 ABI");
static Wall walls[N], *owner;
static void *lifecycle, *stream;
static U32 lastFrame;
static unsigned brightness = 100, boost = 1;
static unsigned audioDepth = 18;
static int running;
static U8 corrected[W*H*3];

static void noop(void* obj) {(void)obj;}
static const char *name(Plugin *p){(void)p;return "K98 Native";}
static const char *description(Plugin *p){(void)p;return "Lingbao K98 USB RGB | 101 keys + 2 zones | Scene + Video";}
static const char *version(Plugin *p){(void)p;return K98_VERSION;}
static void events(Plugin *p,U8 e){(void)p;(void)e;}
static void message(Plugin *p,const char *s){(void)p;(void)s;}
static void output(Output *o,const char *text){if(o && o->vt && o->vt->write)o->vt->write(o,text);}
static void options(Plugin *p,Output *o){
    (void)p;
    output(o,"[{\"name\":\"brightnessfactor\",\"label\":\"ui_browse_properties_brightness\","
        "\"type\":\"slider\",\"min\":0,\"max\":100,\"default\":100},"
        "{\"name\":\"ledbrightness\",\"label\":\"ui_settings_plugins_options_led_plugin_max_brightness\","
        "\"type\":\"checkbox\",\"default\":true},"
        "{\"name\":\"audiodepth\",\"label\":\"K98 Audio (%)\","
        "\"type\":\"slider\",\"min\":0,\"max\":40,\"default\":18}" ZONE_UI "]");
}
static void wallOptions(Wall *w,Output *o){
    if(w->kind==1){
        output(o,"[{\"name\":\"enableleds\",\"text\":\"K98 RGB\",\"icon\":\"fa-lightbulb\","
            "\"type\":\"bool\",\"value\":true},{\"name\":\"k98audio\",\"text\":\"K98 Audio\","
            "\"icon\":\"fa-music\",\"type\":\"bool\",\"value\":true}]");
        return;
    }
    output(o,"[{\"name\":\"enableleds\",\"text\":\"K98 RGB\",\"icon\":\"fa-lightbulb\","
        "\"type\":\"bool\",\"value\":true}]");
}
/* Only accept the bounded boolean and integer options provided by the host. */
static const char *spaces(const char *p){
    while(*p==' '||*p=='\t'||*p=='\r'||*p=='\n')p++;
    return p;
}
static int begins(const char *p,const char *token) {
    while(*token)if(*token++!=*p++)return 0;
    return 1;
}
static int readOption(const char *json,const char *key,int fallback){
    if(!json)return fallback;
    for(const char *p=json;*p;p++){
        if(*p!='"')continue;
        const char *q=p+1,*k=key;
        while(*k && *q==*k){q++;k++;}
        if(*k || *q!='"')continue;
        q=spaces(q+1);
        if(*q!=':')continue;
        q=spaces(q+1);
        if(begins(q,"true"))return 1;
        if(begins(q,"false"))return 0;
        if(*q>='0' && *q<='9'){
            int n=0;
            do{n=n*10+(*q++-'0');if(n>100)return fallback;}while(*q>='0' && *q<='9');
            return n;
        }
    }
    return fallback;
}
static void settings(Plugin *p,const char *json){
    (void)p;
    int b=readOption(json,"brightnessfactor",-1), m=readOption(json,"ledbrightness",-1);
    int d=readOption(json,"audiodepth",-1);
    AcquireSRWLockExclusive(&stream);
    zoneSettings(json);
    if(b>=0)brightness=(unsigned)b;
    if(m==0 || m==1)boost=(unsigned)m;
    if(d>=0 && d<=40)audioDepth=(unsigned)d;
    if(owner)k98_depth(owner->audio?audioDepth:0);
    ReleaseSRWLockExclusive(&stream);
}
/* This executes inside the renderer's subscriber lock. Never touch USB, wait
   for another frame or retain the incoming texture here. */
static void frame(void *cookie,const U8 *rgb,int width,int height){
    if(!cookie || !rgb || width!=W || height!=H || !TryAcquireSRWLockExclusive(&stream))return;
    Wall *w=(Wall*)cookie;
    U32 now=GetTickCount();
    /* Multiple screens can produce frames at the same time. Stick to the
       first live source until it stops, instead of alternating two wallpapers. */
    if(w->enabled && (!owner || owner==w || now-lastFrame>500)){
        if(owner!=w){
#ifndef K98_MOCK
            k98_scene_select(w->monitor);
#endif
            k98_depth(w->audio?audioDepth:0);
            k98_source((unsigned)w->kind);
        }
        owner=w;
        lastFrame=now;
        if(boost || brightness!=100){
            for(unsigned i=0;i<W*H*3;i+=3){
                unsigned max=rgb[i];
                if(rgb[i+1]>max)max=rgb[i+1];
                if(rgb[i+2]>max)max=rgb[i+2];
                unsigned div=(boost && max ? max : 255u)*100u;
                for(unsigned c=0;c<3;c++)
                    corrected[i+c]=(U8)((rgb[i+c]*255u*brightness)/div);
            }
            rgb=corrected;
        }
        k98_submit(rgb,W,H,W*3,K98_RGB);
    }
    ReleaseSRWLockExclusive(&stream);
}
/* All host-side subscribe/unsubscribe calls are serialized, never under the
   stream lock. The host removes subscriptions synchronously. */
static void enableLocked(Wall *w,int on){
    if(!w->source)return;
    if(on>0){
        if(w->subscription<0)
            w->subscription=w->source->vt->subscribe(w->source,W,H,frame,w);
        AcquireSRWLockExclusive(&stream);
        w->enabled=w->subscription>=0;
        ReleaseSRWLockExclusive(&stream);
    }else{
        AcquireSRWLockExclusive(&stream);
        w->enabled=0;
        if(owner==w){owner=0;if(on<0)k98_source(0);else k98_clear();}
        ReleaseSRWLockExclusive(&stream);
        if(w->subscription>=0)
            w->source->vt->unsubscribe(w->source,w->subscription);
        w->subscription=-1;
    }
}
static void activate(Wall *w,U8 on){
    AcquireSRWLockExclusive(&lifecycle);
    enableLocked(w,on);
    ReleaseSRWLockExclusive(&lifecycle);
}
static int kind(Wall *w){return w->kind;}
static void wallSettings(Wall *w,const char *json){
    int on=readOption(json,"enableleds",-1);
    int a=readOption(json,"k98audio",-1);
    if(w->kind==1 && (a==0 || a==1)){
        AcquireSRWLockExclusive(&stream);
        w->audio=a;
        if(owner==w)k98_depth(a?audioDepth:0);
        ReleaseSRWLockExclusive(&stream);
    }
    if(on==0 || on==1)activate(w,(U8)on);
}
static void releaseWall(Wall *w){
    AcquireSRWLockExclusive(&lifecycle);
    enableLocked(w,-1); /* bounded transition only on wallpaper teardown */
    w->source=0;
    ReleaseSRWLockExclusive(&lifecycle);
}
static Wall *deleteWall(Wall *w,unsigned flags){(void)flags;releaseWall(w);return w;}
static const WallTable callbacks={deleteWall,releaseWall,noop,wallOptions,wallSettings,noop,kind,activate};
static Wall *create(Plugin *p,const char *monitor,int type,Source *src){
    (void)p;
    if((type!=1 && type!=3) || !src || !src->vt || !src->vt->subscribe || !src->vt->unsubscribe)return 0;
    Wall *w=0;
    AcquireSRWLockExclusive(&lifecycle);
    if(running)for(unsigned i=0;i<N;i++){
        if(walls[i].source)continue;
        w=walls+i;
        w->vt=&callbacks;
        w->source=src;
        w->kind=type;
        w->audio=type==1;
        unsigned j=0;
        while(monitor && j+1<sizeof(w->monitor) && monitor[j]){
            w->monitor[j]=monitor[j];j++;
        }
        w->monitor[j]=0;
        w->subscription=-1;
        enableLocked(w,1);
        if(w->subscription<0){w->source=0;w=0;}
        break;
    }
    ReleaseSRWLockExclusive(&lifecycle);
    return w;
}
static void release(Plugin *p){
    (void)p;
    AcquireSRWLockExclusive(&lifecycle);
    if(running){
        running=0;
        for(unsigned i=0;i<N;i++){
            enableLocked(&walls[i],0);
            walls[i].source=0;
        }
        k98_stop();
    }
    ReleaseSRWLockExclusive(&lifecycle);
}
static Plugin *destroy(Plugin *p,unsigned flags){(void)flags;release(p);return p;}
static const PluginTable table={
    destroy,noop,noop,release,events,noop,name,description,version,create,options,settings,message
};
static Plugin singleton={&table};
/* Each row is one verified x64 build, not independent lists of fields.
   Recheck host and plugin callback layouts before adding another row. */
static const struct { U32 timestamp, imageSize, checksum; } hosts[]={
    {0x6B21DDAD,0x68F000,0x693B2F}, /* 2.9.50 */
    {0x6B26FEE7,0x691000,0x6892C4}  /* 2.9.74 */
};
#ifdef K98_MOCK
static const U8 *mockImage;
#endif
static int knownBuild(void){
#ifdef K98_MOCK
    const U8 *base=mockImage;
#else
    const U8 *base=(const U8*)GetModuleHandleW(0);
#endif
    if(!base || *(const U16*)base!=0x5A4D || *(const U32*)(base+60)!=0x40)return 0;
    const U8 *pe=base+0x40;
    if(*(const U32*)pe!=0x4550 || *(const U16*)(pe+4)!=0x8664 ||
       *(const U16*)(pe+24)!=0x20B)return 0;
    for(unsigned i=0;i<sizeof(hosts)/sizeof(hosts[0]);i++){
        if(*(const U32*)(pe+8)==hosts[i].timestamp &&
           *(const U32*)(pe+80)==hosts[i].imageSize &&
           *(const U32*)(pe+88)==hosts[i].checksum)return 1;
    }
#ifndef K98_MOCK
    return k98_compatible_update();
#else
    return 0;
#endif
}
EX const char *GetWPExtPluginVersion(void){
    return knownBuild()?"pluginAlphaDev0008":"K98UnsupportedBuild";
}
EX Plugin *CreateWPExtPlugin(void *host){
    if(!host || !knownBuild())return 0;
    AcquireSRWLockExclusive(&lifecycle);
    Plugin *p=0;
    if(!running){
        brightness=100;boost=1;audioDepth=18;zonesInitialized=0;
#ifdef K98_MOCK
        running=k98_start_dry();
#else
        running=k98_start();
#endif
        if(running)p=&singleton;
    }
    ReleaseSRWLockExclusive(&lifecycle);
    return p;
}
