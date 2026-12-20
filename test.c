/* Mock the host ABI and replace all HID operations at compile time. */
#define K98_MOCK
#define K98_OFFLINE_TEST
#include "plugin.c"
#include "device/k98_device.c"
#define K98_SCENE_TEST
#include "device/scene.c"
#define CHECK(cond) do { if(!(cond)) return __LINE__; } while(0)
typedef struct {
    Source src;
    FrameFn deliver;
    void *ctx;
    int count;
} Mock;
static int subscribe(Source *source,int width,int height,FrameFn fn, void *ctx){
    Mock *s=(Mock*)source;
    if(width!=80||height!=10||!fn||s->deliver)return -1;
    s->deliver=fn;s->ctx=ctx;
    return ++s->count;
}
static int failure;
static void unsubscribe(Source *source,int id){
    Mock *s=(Mock*)source;
    if(!s->deliver||id!=s->count)failure=1;
    s->deliver=0;
}
static const SourceTable hostTable={0,subscribe,unsubscribe};
static const char *reply;
static void writeOption(Output *out,const char *text){(void)out;reply=text;}
static const OutTable outputTable={{0,0,0},writeOption};
static Output outputObject={&outputTable};
static U8 data[W*H*3];
static Mock scene={{&hostTable},0,0,0}, video={{&hostTable},0,0,0};
static K98Stats sample;
/* PE header fields only. No host executables are needed by this test. */
static U32 image[40];
U32 __stdcall test_main(void){
    static const char profile[]="{\"User\":{\"general\":{\"wallpaperconfig\":{"
        "\"layout\":2,\"profile\":{\"source\":\"Monitor1\"},"
        "\"selectedwallpapers\":{\"Monitor0\":{\"file\":\"wrong\"},"
        "\"Monitor1\":{\"file\":\"D:/audio/scene.pkg\"}}}}}}";
    static char selectedPath[64];
    CHECK(number("Monitor12")==12 && number("Monitor4x")==-1);
    CHECK(get_string(selected(profile,"User",0),selectedPath,sizeof(selectedPath)));
    CHECK(begins(selectedPath,"D:/audio/scene.pkg"));
    CHECK(!selected(profile,"Other",0));
    static const char dual[]="{\"User\":{\"general\":{\"wallpaperconfig\":{"
        "\"layout\":0,\"profile\":{\"source\":\"Monitor1\"},"
        "\"selectedwallpapers\":{\"Monitor1\":{\"file\":\"D:/audio/scene.pkg\"}}}}}}";
    CHECK(!selected(dual,"User",-1) && !selected(dual,"User",0));
    CHECK(selected(dual,"User",1));
    CHECK(supports_audio("{\"general\":{\"supportsaudioprocessing\":true}}"));
    CHECK(!supports_audio("{\"general\":{\"supportsaudioprocessing\":false}}"));
    CHECK(!supports_audio("{\"general\":{\"x\":{\"supportsaudioprocessing\":true}}}"));
    CHECK(!supports_audio("{\"general\":{\"supportsaudioprocessing\":\"true\"}}"));
    CHECK(!supports_audio("{\"malformed\":\"\\"));
    CHECK(!knownBuild() && !CreateWPExtPlugin(&scene));
    mockImage=(const U8*)image;
    image[0]=0x5A4D;
    image[15]=0x40;
    U32 *pe=image+16;
    pe[0]=0x4550;pe[1]=0x8664;pe[6]=0x20B;
    pe[2]=0x6B21DDAD;pe[20]=0x68F000;pe[22]=0x693B2F;
    CHECK(begins(GetWPExtPluginVersion(),"pluginAlphaDev0008"));
    pe[2]=0x6B26FEE7;
    CHECK(!knownBuild() && !CreateWPExtPlugin(&scene));
    pe[20]=0x691000;pe[22]=0x6892C4;
    CHECK(knownBuild());
    const unsigned fields[]={0,15,16,17,18,22,36,38};
    for(unsigned i=0;i<sizeof(fields)/sizeof(fields[0]);i++){
        image[fields[i]]^=1;
        CHECK(begins(GetWPExtPluginVersion(),"K98UnsupportedBuild"));
        CHECK(!CreateWPExtPlugin(&scene) && !running);
        image[fields[i]]^=1;
    }
    CHECK(begins(GetWPExtPluginVersion(),"pluginAlphaDev0008"));
    CHECK(!CreateWPExtPlugin(0));
    for(int pass=0;pass<3;pass++){
        Plugin *p=CreateWPExtPlugin(&scene);
        CHECK(p && !CreateWPExtPlugin(&scene));
        CHECK(begins(p->vt->version(p),"3.0.2"));
        p->vt->init(p);
        p->vt->options(p,&outputObject);
        CHECK(reply && begins(reply,"[{"));
        CHECK(!p->vt->create(p,"Monitor0",2,0));
        Wall *a=p->vt->create(p,"Monitor0",1,&scene.src);
        Wall *b=p->vt->create(p,"Monitor1",3,&video.src);
        CHECK(a && b && scene.deliver && video.deliver);
        CHECK(a->vt->type(a)==1 && b->vt->type(b)==3);
        a->vt->options(a,&outputObject);
        CHECK(reply && begins(reply,"[{\"name\":\"enableleds\""));
        for(unsigned i=0;i<sizeof(data);i+=3){data[i]=12;data[i+1]=24;data[i+2]=48;}
        scene.deliver(scene.ctx,data,79,10);
        CHECK(!owner);
        for(int i=0;i<5;i++){scene.deliver(scene.ctx,data,80,10);Sleep(10);}
        video.deliver(video.ctx,data,80,10);
        CHECK(owner==a && corrected[0]==63 && corrected[1]==127 && corrected[2]==255);
        k98_stats(&sample);
        CHECK(sample.received>0 && sample.state==K98_DRY && sample.source_lit==101 && !sample.sent);
        p->vt->settings(p,"{\"brightnessfactor\": 50, \"ledbrightness\": false}");
        scene.deliver(scene.ctx,data,80,10);
        CHECK(corrected[0]==6 && corrected[2]==24);
        a->vt->settings(a,"{\"enableleds\":false}");
        CHECK(!scene.deliver && !owner);
        video.deliver(video.ctx,data,80,10);
        CHECK(owner==b);
        a->vt->settings(a,"{\"enableleds\":true}");
        CHECK(scene.deliver);
        a->vt->release(a);
        for(int i=0;i<100;i++){
            a=p->vt->create(p,"Monitor0",1,&scene.src);
            CHECK(a && scene.deliver);
            a->vt->release(a);
        }
        p->vt->release(p);
        CHECK(!scene.deliver && !video.deliver && !owner && !running && !failure);
    }
    return 0;
}
