/* Compile only with build.ps1 -Test. This binary contains no hardware calls,
   no driver enumeration and no diagnostic file access. */
#define K98_OFFLINE_TEST
#include "k98_device.c"
#define CHECK(q) do { if(!(q)) return __LINE__; } while(0)
static Frame a,b;
static Filter guard;
static U8 rgb[10][80][3],seen[126];
static K98Stats snap;

static int check_mapping(void) {
    for(U32 y=0;y<10;y++) for(U32 x=0;x<80;x++) {
        rgb[y][x][0]=(U8)x;
        rgb[y][x][1]=(U8)y;
        rgb[y][x][2]=123;
    }
    CHECK(!map_frame(&a,0,1,1,0,K98_RGB));
    CHECK(!map_frame(&a,&rgb[0][0][0],0,1,0,K98_RGB));
    CHECK(!map_frame(&a,&rgb[0][0][0],80,10,239,K98_RGB));
    CHECK(!map_frame(&a,&rgb[0][0][0],80,10,240,8));
    CHECK(map_frame(&a,&rgb[0][0][0],80,10,0,K98_RGB));
    CHECK(same(a.bytes,rgb_header,8));
    CHECK(lit_count(&a)==101);
    for(U32 i=0;i<LEDS;i++) {
        U32 slot=layout[i].slot;
        CHECK(slot<126 && !seen[slot]);
        seen[slot]=1;
        const U8 *p=a.bytes+START+3*slot;
        CHECK(p[0]==(layout[i].x2*40)/627);
        CHECK(p[1]==(layout[i].y2*5)/188);
        CHECK(p[2]==123);
    }
    for(U32 i=0;i<126;i++) if(!seen[i]) {
        const U8 *p=a.bytes+START+3*i;
        CHECK(!(p[0]|p[1]|p[2]));
    }
    for(U32 i=END;i<REPORT;i++) CHECK(!a.bytes[i]);
    CHECK(a.bytes[8]==1 && a.bytes[9]==0); /* Esc */
    CHECK(a.bytes[8+3*108]==78 && a.bytes[9+3*108]==0); /* End */
    CHECK(a.bytes[8+3*112]==78 && a.bytes[9+3*112]==8); /* NumEnter */
    CHECK(map_frame(&a,&rgb[0][0][0],80,10,240,K98_BGR|K98_FLIP_Y));
    CHECK(a.bytes[8]==123 && a.bytes[9]==9 && a.bytes[10]==1);
    static const U8 packed[]={1,2,3,77,4,5,6,88};
    CHECK(map_frame(&a,packed,1,1,0,K98_BGRA));
    CHECK(a.bytes[8]==3 && a.bytes[9]==2 && a.bytes[10]==1);
    CHECK(map_frame(&a,packed,1,2,4,K98_RGBA|K98_FLIP_Y));
    CHECK(a.bytes[8]==4 && a.bytes[9]==5 && a.bytes[10]==6);
    return 0;
}
static int check_timing(void) {
    reset_filter(&guard);
    blank(&b);
    render(&guard,&a,1,101,1000);
    CHECK(lit_count(&guard.rendered)==101);
    /* Music cannot raise the ceiling, lose hue, or dim cumulatively. */
    blank(&worker.filter.rendered);
    worker.filter.rendered.bytes[8]=200;
    worker.filter.rendered.bytes[9]=100;
    for(int i=0;i<20;i++)modulate(&worker,18,10);
    CHECK(worker.output.bytes[8]==168 && worker.output.bytes[9]==84);
    modulate(&worker,18,100);
    CHECK(worker.output.bytes[8]==200 && worker.output.bytes[9]==100);
    for(int i=0;i<35;i++)modulate(&worker,18,0);
    CHECK(worker.output.bytes[8]==200 && !worker.envelope);
    modulate(&worker,0,80);
    CHECK(same(worker.output.bytes,worker.filter.rendered.bytes,REPORT));
    render(&guard,&b,2,0,10000);
    render(&guard,&b,3,0,129999);
    CHECK(lit_count(&guard.rendered)==101);
    render(&guard,&a,4,101,130000);
    render(&guard,&b,5,0,150000);
    CHECK(lit_count(&guard.rendered)==101);
    render(&guard,&b,6,0,270000);
    CHECK(lit_count(&guard.rendered)==0);
    static const U32 quiet[]={0,85,649,650,651,60000};
    static const I64 durations[]={1,12000,20000,110000};
    for(U32 i=0;i<6;i++) for(int k=0;k<2;k++) for(U32 d=0;d<4;d++) {
        I64 t=next_send(500000,500000+durations[d],quiet[i],k)-500000;
        I64 gap=quiet[i]<650 || k?100000:67000;
        CHECK(t>=gap && t>=durations[d]+52000);
        CHECK(t==gap || t==durations[d]+52000);
    }
    return 0;
}
static int check_worker(void) {
    static Consumer eligibility;
    CHECK(!audio_allowed(&eligibility,18));
    eligibility.keyboard=(Handle)(U64)1;
    CHECK(!audio_allowed(&eligibility,18));
    eligibility.stats.state=K98_STREAMING;
    CHECK(audio_allowed(&eligibility,18) && !audio_allowed(&eligibility,0));
    eligibility.blocked=1;
    CHECK(!audio_allowed(&eligibility,18));
    eligibility.blocked=0;
    eligibility.keyboard=0;
    CHECK(!audio_allowed(&eligibility,18));
    CHECK(!k98_submit(rgb,80,10,0,K98_RGB));
    CHECK(k98_start_dry());
    CHECK(!k98_start());
    CHECK(k98_submit(rgb,80,10,0,K98_RGB));
    Sleep(160);
    k98_stats(&snap);
    CHECK(snap.state==K98_DRY && !snap.sent && snap.received==1);
    CHECK(snap.processed>0 && snap.source_lit==101);
    k98_stop();
    CHECK(k98_start());
    for(U32 i=0;i<42;i++) {
        rgb[0][1][0]=(U8)i;
        k98_submit(rgb,80,10,0,K98_RGB);
        Sleep(16);
    }
    k98_stats(&snap);
    CHECK(snap.state==K98_STREAMING && snap.sent>=3 && snap.received>=30);
    CHECK(snap.last_gap_ms>=67 && snap.usb_lit==101 && !snap.black_sent);
    /* Simulate a decoder that reports black for half a second on switch. */
    k98_source(0);
    Sleep(70);
    k98_source(3);
    static U8 dark[80*10*3];
    for(unsigned i=0;i<10;i++) {
        k98_submit(dark,80,10,0,K98_RGB);
        Sleep(50);
    }
    k98_stats(&snap);
    CHECK(snap.usb_lit==101 && !snap.black_sent && snap.skipped_black>=7);
    for(unsigned i=0;i<3;i++) {
        k98_submit(rgb,80,10,0,K98_RGB);
        Sleep(50);
    }
    k98_stats(&snap);
    CHECK(snap.source_kind==3 && snap.usb_lit==101 && !snap.black_sent);
    k98_clear();
    Sleep(160);
    k98_stats(&snap);
    CHECK(snap.state==K98_WAITING && !snap.usb_lit);
    U32 prev=snap.sent;
    Sleep(130);
    k98_stats(&snap);
    CHECK(snap.sent==prev);
    CHECK(k98_submit(rgb,80,10,0,K98_RGB));
    Sleep(240);
    k98_stats(&snap);
    CHECK(snap.sent>prev && snap.usb_lit==101);
    k98_source(0);
    Sleep(1700);
    k98_stats(&snap);
    CHECK(snap.state==K98_WAITING && !snap.usb_lit);
    k98_source(3);
    for(unsigned i=0;i<32;i++) {
        k98_submit(dark,80,10,0,K98_RGB);
        Sleep(50);
    }
    k98_stats(&snap);
    CHECK(snap.state==K98_STREAMING && snap.black_sent>0 && snap.usb_lit==0);
    k98_stop();
    k98_stop();
    k98_stats(&snap);
    CHECK(snap.state==K98_OFF);
    return 0;
}
#include "zones_test.inc"
unsigned __stdcall test_main(void) {
    int failure=check_mapping();
    if(!failure) failure=check_timing();
    if(!failure) failure=check_zones();
    if(!failure) failure=check_worker();
    k98_stop();
    return (unsigned)failure;
}
