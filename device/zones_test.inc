/* Unit and worker tests on simulated feature reports only. */
static void sample_profile(void) {
    clear_bytes(&zone_mock,sizeof(zone_mock));
    for(unsigned i=0;i<128;i++)zone_mock.board.b[i]=(U8)(i*37+17);
    zone_mock.board.b[18]=2; zone_mock.board.b[19]=1;
    zone_mock.board.b[20]=0; zone_mock.board.b[21]=0;
    zone_mock.board.b[28]=4;
    zone_mock.board.b[126]=90; zone_mock.board.b[127]=165;
}
static int check_zones(void) {
    static Consumer c;
    static Profile before,next;
    sample_profile();
    copy_bytes(&before,&zone_mock.board,128);
    ZoneJob j={{4,2,2,2},3,1};
    CHECK(zone_plan(&j,&before,&next) && zone_allowed(&j,&before,&next));
    CHECK(next.b[18]==3 && next.b[19]==2 && next.b[20]==2 && next.b[28]==1);
    for(unsigned i=0;i<128;i++)if(i!=18 && i!=19 && i!=20 && i!=28){
        CHECK(next.b[i]==before.b[i]);
        next.b[i]^=1;
        CHECK(!zone_allowed(&j,&before,&next));
        next.b[i]^=1;
    }
    for(unsigned side=1;side<=5;side++)for(unsigned top=1;top<=5;top++){
        j.value.side=side; j.value.top=top;
        CHECK(zone_plan(&j,&before,&next) && zone_allowed(&j,&before,&next));
        CHECK(next.b[18]==side-1 && next.b[28]==top-1);
        CHECK(next.b[19]==(side>=4?2:1) && next.b[20]==(side>=2?2:0));
    }
    j.value.side=9;
    CHECK(!zone_plan(&j,&before,&next));
    j.value.side=4; j.value.top=2;
    /* Exercise the worker transaction synchronously without a thread. */
    shared.running=1;
    for(unsigned f=0;f<11;f++){
        sample_profile();
        shared.zones_pending=j.mask;shared.zones_revision=j.revision;
        if(f==1)zone_mock.fail_read=1;
        if(f==2)zone_mock.board.b[126]=0;
        if(f==3)zone_mock.bad_header=1;
        if(f==4)zone_mock.alter_read=2;
        if(f==5)zone_mock.fail_backup=1;
        if(f==6)zone_mock.alter_read=3;
        if(f==7)shared.zones_revision++;
        if(f==8)zone_mock.fail_save=1;
        if(f==9)zone_mock.alter_read=4;
        if(f==10)zone_mock.fail_read=5;
        run_zone_job(&c,&j);
        static const unsigned expected[]={Z_OK,Z_READ,Z_READ,Z_READ,Z_UNSTABLE,
            Z_BACKUP,Z_UNSTABLE,Z_CANCELLED,Z_WRITE,Z_VERIFY,Z_VERIFY};
        CHECK(c.stats.zone_status==expected[f]);
        CHECK(zone_mock.writes==((f==0||f>=8)?1u:0u));
        CHECK(shared.zones_pending==(f==7?3u:0u));
        if(!f){
            CHECK(same(zone_mock.backup.b,before.b,128));
            shared.zones_pending=j.mask;
            run_zone_job(&c,&j);
            CHECK(c.stats.zone_status==Z_UNCHANGED && zone_mock.writes==1);
        }
    }
    shared.running=0;
    sample_profile();
    CHECK(k98_start());
    k98_zones(j.value,K98_SIDE);
    k98_zones(j.value,K98_TOP);
    Sleep(150);
    k98_stats(&snap);
    CHECK(snap.zone_events==0);
    for(int i=0;i<60 && !snap.zone_events;i++){Sleep(50);k98_stats(&snap);}
    CHECK(snap.zone_status==Z_OK && snap.zone_mask==3 && snap.zone_writes==1);
    CHECK(snap.state==K98_WAITING && !snap.sent);
    CHECK(k98_submit(rgb,80,10,0,K98_RGB));
    /* Physical change between applies. A top-only edit must preserve it. */
    zone_mock.board.b[19]=6;
    j.value.top=5;
    k98_zones(j.value,K98_TOP);
    for(int i=0;i<60 && snap.zone_events<2;i++){Sleep(50);k98_stats(&snap);}
    CHECK(snap.zone_status==Z_OK && snap.zone_mask==2 && snap.zone_writes==2);
    CHECK(zone_mock.board.b[19]==6 && zone_mock.board.b[28]==4 && snap.sent>0);
    k98_zones(j.value,K98_SIDE);
    j.value.side=0;
    k98_zones(j.value,K98_SIDE);
    k98_stop();
    CHECK(zone_mock.writes==2);
    return 0;
}
