/* Windows x64 WASAPI playback spectrum, no SDK headers or CRT.
   Captures the shared default multimedia RENDER endpoint only. Every buffer
   is reduced to three bands on the reader thread, then released immediately.
   Nothing outside this file sees any sample data or endpoint identifiers. */
#include "k98_win.h"
#include "audio.h"

typedef long Hr;
typedef struct {
    U32 channels, stride, bytes, floating, rate;
} Format;
static U32 le16(const U8 *p) {return (U32)p[0] | ((U32)p[1]<<8);}
static U32 le32(const U8 *p) {return le16(p) | (le16(p+2)<<16);}

/* WAVEFORMATEX / WAVEFORMATEXTENSIBLE. Extensible PCM valid bits are
   left aligned in the container, so the top 16 bits suffice here. */
static int parse_format(const U8 *p,Format *f) {
    if(!p)return 0;
    U32 tag=le16(p), channels=le16(p+2), rate=le32(p+4);
    U32 stride=le16(p+12), bits=le16(p+14);
    if(tag==0xfffe) {
        if(le16(p+16)<22 || le16(p+18)>bits)return 0;
        static const U8 tail[]={0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
        for(U32 i=0;i<sizeof(tail);i++)if(p[28+i]!=tail[i])return 0;
        tag=le32(p+24);
    }
    if(!channels || channels>32 || rate<8000 || rate>384000 ||
       (bits!=16 && bits!=24 && bits!=32) || stride!=channels*(bits/8))return 0;
    if(tag!=1 && !(tag==3 && bits==32))return 0;
    f->channels=channels;
    f->rate=rate;
    f->bytes=bits/8;
    f->stride=stride;
    f->floating=tag==3;
    return 1;
}
static int sample16(const U8 *p,const Format *f) {
    if(!f->floating)return (short)le16(p+f->bytes-2);
    /* Decode IEEE single precision to Q15, clipping invalid or loud inputs.
       Avoid changing host FP settings or linking the MSVC runtime. */
    U32 raw=le32(p),exp=(raw>>23)&255u;
    if(exp<112 || exp==255)return 0;
    int v=exp>=127?32767:(int)(((raw&0x7fffffu)|0x800000u)>>(135u-exp));
    return raw>>31?-v:v;
}
typedef struct {int dc,low,mid;} Channel;
typedef struct {
    Channel ch[2];
    Format fmt;
    U32 dc,low,mid,window,count;
    U64 energy;
    unsigned level;
} Spectrum;
static void zero_audio(volatile void *p,U32 bytes) {
    volatile U8 *d=(volatile U8*)p;
    for(U32 i=0;i<bytes;i++)d[i]=0;
}
static U32 pole(U32 rate,U32 hz) {
    /* First-order lowpass gain 2*pi*f / (fs + 2*pi*f), Q16. */
    U32 f=(hz*6283u+500u)/1000u;
    return (f*65536u)/(f+rate);
}
static int init_spectrum(Spectrum *s,const U8 *fmt) {
    zero_audio(s,sizeof(*s));
    if(!parse_format(fmt,&s->fmt))return 0;
    s->dc=pole(s->fmt.rate,24);
    s->low=pole(s->fmt.rate,180);
    s->mid=pole(s->fmt.rate,2200);
    s->window=s->fmt.rate/50;
    return 1;
}
static int filter_step(int previous,int x,U32 gain) {
    return previous+(int)(((I64)(x-previous)*gain)>>16);
}
static U32 magnitude(int n){return (U32)(n<0?-n:n);}
static void settle(Spectrum *s,U32 amplitude) {
    /* Gentle noise gate, soft limiting and fast attack / slow release. */
    U32 a=amplitude>12?amplitude-12:0;
    unsigned target=(unsigned)(a*100u/(a+900u));
    s->level=target>s->level?(s->level+target*2+2)/3:(s->level*4+target)/5;
}
static void process(Spectrum *s,const U8 *data,U32 frames) {
    const Format *f=&s->fmt;
    const U32 channels=f->channels>2?2:f->channels;
    for(U32 i=0;i<frames;i++){
        for(U32 j=0;j<channels;j++){
            /* Independent channels avoid cancellation on out-of-phase stereo. */
            int x=data?sample16(data+j*f->bytes,f)*256:0;
            Channel *c=&s->ch[j];
            c->dc=filter_step(c->dc,x,s->dc);
            c->low=filter_step(c->low,x,s->low);
            c->mid=filter_step(c->mid,x,s->mid);
            U32 bass=magnitude(c->low-c->dc);
            U32 mid=magnitude(c->mid-c->low);
            U32 high=magnitude(x-c->mid);
            s->energy+=bass*4+mid*2+high;
        }
        if(++s->count>=s->window){
            settle(s,(U32)(s->energy/(s->count*channels*1024u)));
            s->energy=0;
            s->count=0;
        }
        if(data)data+=f->stride;
    }
}

#ifndef K98_AUDIO_TEST
/* Minimal ABI declarations for the required COM methods. */
extern int k98_scene_active(void);
#define OLE32 WIN
OLE32 Hr __stdcall CoInitializeEx(void*,U32);
OLE32 void __stdcall CoUninitialize(void);
OLE32 Hr __stdcall CoCreateInstance(const Guid*,void*,U32,const Guid*,void**);
OLE32 void __stdcall CoTaskMemFree(void*);
static const Guid mmClass={0xbcde0395,0xe52f,0x467c,{0x8e,0x3d,0xc4,0x57,0x92,0x91,0x69,0x2e}};
static const Guid mmEnum={0xa95664d2,0x9614,0x4f35,{0xa7,0x46,0xde,0x8d,0xb6,0x36,0x17,0xe6}};
static const Guid audioClient={0x1cb9ad4c,0xdbfa,0x4c32,{0xb1,0x78,0xc2,0xf5,0x68,0xa7,0x03,0xb2}};
static const Guid audioCapture={0xc8adbd64,0xe71e,0x48a0,{0xa4,0xde,0x18,0x5c,0x39,0x5c,0xd3,0x17}};
typedef struct {void *reserved[2]; U32 (*release)(void*);} Unknown;
typedef struct {
    Unknown base;
    void *enumEndpoints;
    Hr (*getDefault)(void*,int,int,void**);
} Enumerator;
typedef struct {
    Unknown base;
    Hr (*activate)(void*,const Guid*,U32,void*,void**);
    void *openStore;
    Hr (*id)(void*,U16**);
} Endpoint;
typedef struct {
    Unknown base;
    Hr (*initialize)(void*,int,U32,I64,I64,const U8*,const Guid*);
    void *getSize,*getLatency,*getPadding,*isSupported;
    Hr (*getMix)(void*,U8**);
    void *getPeriod;
    Hr (*start)(void*);
    Hr (*stop)(void*);
    void *reset,*setEvent;
    Hr (*service)(void*,const Guid*,void**);
} Client;
typedef struct {
    Unknown base;
    Hr (*get)(void*,U8**,U32*,U32*,U64*,U64*);
    Hr (*put)(void*,U32);
    Hr (*next)(void*,U32*);
} Reader;
#define VT(iface,p) (*(const iface* const *)(p))
static void drop(void *p){if(p)VT(Unknown,p)->release(p);}
typedef struct {
    void *manager,*client,*reader;
    U16 *id;
    int started;
    Spectrum bands;
    U32 checked,decayed;
} Session;

static int default_output(void *manager,void **out){
    /* eRender=0, eMultimedia=1. Never fall back to a recording endpoint. */
    return VT(Enumerator,manager)->getDefault(manager,0,1,out)>=0 && *out;
}
static int same_output(Session *s){
    void *endpoint=0;
    U16 *id=0;
    int same=0;
    if(default_output(s->manager,&endpoint) &&
       VT(Endpoint,endpoint)->id(endpoint,&id)>=0 && id){
        U32 i=0;
        while(id[i] && id[i]==s->id[i])i++;
        same=id[i]==s->id[i];
    }
    if(id)CoTaskMemFree(id);
    drop(endpoint);
    return same;
}
static void disconnect(Session *s){
    if(s->started)VT(Client,s->client)->stop(s->client);
    drop(s->reader);drop(s->client);drop(s->manager);
    if(s->id)CoTaskMemFree(s->id);
    zero_audio(s,sizeof(*s));
}
static int connect_output(Session *s){
    void *ep=0;
    U8 *mix=0;
    if(CoCreateInstance(&mmClass,0,1,&mmEnum,&s->manager)<0 || !s->manager ||
       !default_output(s->manager,&ep) ||
       VT(Endpoint,ep)->id(ep,&s->id)<0 || !s->id ||
       VT(Endpoint,ep)->activate(ep,&audioClient,23,0,&s->client)<0 || !s->client)
        goto finish;
    void *cl=s->client;
    const Client *v=VT(Client,cl);
    if(v->getMix(cl,&mix)<0 || !init_spectrum(&s->bands,mix) ||
       /* Shared mode, AUDCLNT_STREAMFLAGS_LOOPBACK, 150 ms buffer. */
       v->initialize(cl,0,0x00020000u,1500000,0,mix,0)<0 ||
       v->service(cl,&audioCapture,&s->reader)<0 || !s->reader ||
       v->start(cl)<0)goto finish;
    s->started=1;
    s->checked=s->decayed=GetTickCount();
finish:
    if(mix)CoTaskMemFree(mix);
    drop(ep);
    if(!s->started)disconnect(s);
    return s->started;
}
static int read_audio(Session *s,U32 now){
    if(now-s->checked>=2500){
        s->checked=now;
        if(!same_output(s))return 0;
    }
    void *r=s->reader;
    const Reader *v=VT(Reader,r);
    /* Bound catch-up work so stop and device changes always take priority. */
    for(int i=0;i<16;i++){
        U32 count=0;
        if(v->next(r,&count)<0)return 0;
        if(!count)break;
        U32 flags=0,frames=0;
        U8 *data=0;
        Hr hr=v->get(r,&data,&frames,&flags,0,0);
        if(hr<0)return 0;
        if(!frames)break; /* AUDCLNT_S_BUFFER_EMPTY */
        int valid=frames<=s->bands.fmt.rate;
        if(valid)process(&s->bands,(flags&2u)?0:data,frames);
        if(v->put(r,frames)<0 || !valid)return 0;
        s->decayed=now;
    }
    /* The engine can stop sending packets entirely when playback ends. */
    if(now-s->decayed>=40){
        process(&s->bands,0,s->bands.window*2);
        s->decayed=now;
    }
    return 1;
}

static void *audio_lock;
static struct {
    Handle thread,changed;
    int alive,enabled;
    unsigned level,status;
} ctl;
static void lock_audio(void){AcquireSRWLockExclusive(&audio_lock);}
static void unlock_audio(void){ReleaseSRWLockExclusive(&audio_lock);}
static U32 __stdcall analyze(void *unused){
    (void)unused;
    static Session session;
    int com=0;
    for(;;){
        lock_audio();
        int alive=ctl.alive,on=ctl.enabled;
        unlock_audio();
        if(!alive)break;
        if(!on){
            if(session.started)disconnect(&session);
            WaitForSingleObject(ctl.changed,0xffffffffu);
            continue;
        }
        if(!k98_scene_active()){
            if(session.started)disconnect(&session);
            lock_audio();
            if(ctl.enabled && ctl.alive){ctl.status=3;ctl.level=0;}
            unlock_audio();
            WaitForSingleObject(ctl.changed,500);
            continue;
        }
        if(!com)com=CoInitializeEx(0,0)>=0;
        if(com && !session.started)connect_output(&session);
        if(session.started && !read_audio(&session,GetTickCount()))disconnect(&session);
        lock_audio();
        if(ctl.enabled && ctl.alive){
            ctl.status=session.started?2:1;
            ctl.level=session.started?session.bands.level:0;
        }
        unlock_audio();
        WaitForSingleObject(ctl.changed,session.started?14:2500);
    }
    disconnect(&session);
    if(com)CoUninitialize();
    return 0;
}
int k98_audio_start(void){
    lock_audio();
    if(!ctl.thread){
        ctl.changed=CreateEventW(0,0,0,0);
        if(ctl.changed){
            ctl.alive=1;
            ctl.thread=CreateThread(0,0,analyze,0,0,0);
            if(!ctl.thread){
                ctl.alive=0;
                CloseHandle(ctl.changed);
                ctl.changed=0;
            }
        }
    }
    int ok=ctl.thread!=0;
    unlock_audio();
    return ok;
}
void k98_audio_enable(int enabled){
    lock_audio();
    if(ctl.alive && ctl.enabled!=!!enabled){
        ctl.enabled=!!enabled;
        ctl.level=0;
        ctl.status=ctl.enabled?1:0;
        SetEvent(ctl.changed);
    }
    unlock_audio();
}
unsigned k98_audio_level(void){
    lock_audio();unsigned v=ctl.level;unlock_audio();return v;
}
unsigned k98_audio_status(void){
    lock_audio();unsigned v=ctl.status;unlock_audio();return v;
}
void k98_audio_stop(void){
    lock_audio();
    Handle thread=ctl.thread;
    if(!thread){unlock_audio();return;}
    ctl.alive=ctl.enabled=0;
    ctl.status=ctl.level=0;
    SetEvent(ctl.changed);
    unlock_audio();
    WaitForSingleObject(thread,0xffffffffu);
    lock_audio();
    CloseHandle(thread);
    CloseHandle(ctl.changed);
    ctl.thread=ctl.changed=0;
    unlock_audio();
}
#endif
