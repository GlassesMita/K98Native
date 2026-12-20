/* CPU-only synthetic samples. No Core Audio calls or device access. */
#define K98_AUDIO_TEST
#include "audio.c"
#define CHECK(c) do{if(!(c))return __LINE__;}while(0)
static U8 pcm[]={1,0,2,0,0x80,0xbb,0,0,0,0xee,2,0,4,0,16,0,0,0};
static U8 floating[]={0xfe,0xff,2,0,0x80,0xbb,0,0,0,0xdc,5,0,8,0,32,0,22,0,
    32,0,3,0,0,0,3,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113};
static const U8 unit[]={0,0,0x80,0x3f,0,0,0,0xbf,0,0,0xc0,0x7f};
static Spectrum dsp;
static short samples[960*2];
static unsigned tone(U32 period) {
    /* Independent L/R in opposite phase. A mono sum would lose all energy. */
    init_spectrum(&dsp,pcm);
    for(U32 i=0;i<960;i++){
        samples[2*i]=(short)((i%period)<period/2?1100:-1100);
        samples[2*i+1]=(short)-samples[2*i];
    }
    for(U32 i=0;i<10;i++)process(&dsp,(U8*)samples,960);
    return dsp.level;
}
unsigned __stdcall test_main(void){
    CHECK(!init_spectrum(&dsp,0));
    CHECK(init_spectrum(&dsp,pcm));
    process(&dsp,0,960);
    CHECK(!dsp.level && dsp.window==960);
    CHECK(init_spectrum(&dsp,floating));
    CHECK(sample16(unit,&dsp.fmt)==32767);
    CHECK(sample16(unit+4,&dsp.fmt)==-16384);
    CHECK(!sample16(unit+8,&dsp.fmt));
    floating[16]=20;
    CHECK(!init_spectrum(&dsp,floating));
    floating[16]=22;
    floating[39]=0;
    CHECK(!init_spectrum(&dsp,floating));
    unsigned bass=tone(480);  /* 100 Hz */
    unsigned mid=tone(48);    /* 1 kHz */
    unsigned high=tone(6);    /* 8 kHz */
    CHECK(bass<=100 && bass>mid && mid>high && high>0);
    process(&dsp,0,960*30);
    CHECK(!dsp.level);
    return 0;
}
