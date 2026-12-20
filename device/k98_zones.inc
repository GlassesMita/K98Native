/* Infrequent onboard presets for the wired K98. Only consume() calls the
   transaction below. UI changes are coalesced; no frame, startup, timer
   repetition, reconnect, or wallpaper event enqueues a save. */
enum {
    Z_OK=1,Z_UNCHANGED,Z_CONFLICT,Z_DEVICE,Z_READ,Z_UNSTABLE,Z_BACKUP,
    Z_CANCELLED,Z_WRITE,Z_VERIFY,Z_INVALID
};
enum { PROFILE_SIZE=128, Z_DELAY_MS=1600 };
typedef struct { K98Zones value; U32 mask,revision; } ZoneJob;
typedef struct { U8 b[PROFILE_SIZE]; } Profile;
static Profile original,planned,observed;
static Frame zone_packet;
static const U8 zone_query[]={6,0x84,0,0,1,0,128,0};

static int valid_zones(K98Zones z) {
    return z.side<=5 && z.top<=5 && z.color<=6 && z.light>=1 && z.light<=4;
}
void k98_zones(K98Zones z,unsigned changed) {
    if(!valid_zones(z) || !changed || (changed & ~3u))return;
    enter();
    if(shared.running && !shared.dry) {
        shared.zones=z;
        shared.zones_pending|=changed;
        if(!z.side)shared.zones_pending&=~(U32)K98_SIDE;
        if(!z.top)shared.zones_pending&=~(U32)K98_TOP;
        ++shared.zones_revision;
        shared.zones_tick=GetTickCount();
        SetEvent(shared.event);
    }
    leave();
}
/* Called under lock. A job stays pending until claimed or cancelled so
   edits arriving during the read phase cannot drop the other zone. */
static U32 next_zone_job(ZoneJob *job) {
    if(shared.dry || !shared.zones_pending)return 0xffffffffu;
    U32 elapsed=GetTickCount()-shared.zones_tick;
    if(elapsed<Z_DELAY_MS)return Z_DELAY_MS-elapsed;
    job->value=shared.zones;
    job->revision=shared.zones_revision;
    job->mask=shared.zones_pending;
    return 0;
}
static int claim_zone_job(const ZoneJob *j) {
    enter();
    int ok=shared.running && !shared.dry && shared.zones_revision==j->revision &&
           shared.zones_pending==j->mask;
    if(ok)shared.zones_pending=0;
    leave();
    return ok;
}
static int profile_valid(const Profile *p) {
    return p->b[126]==0x5a && p->b[127]==0xa5;
}
static int zone_plan(const ZoneJob *j,const Profile *before,Profile *out) {
    K98Zones z=j->value;
    if(!j->mask || j->mask>3 || !valid_zones(z) || !profile_valid(before) ||
       ((j->mask & K98_SIDE) && !z.side) || ((j->mask & K98_TOP) && !z.top))return 0;
    copy_bytes(out,before,PROFILE_SIZE);
    if(j->mask & K98_SIDE){
        out->b[0x12]=(U8)(z.side-1);
        if(z.side>=4)out->b[0x13]=(U8)z.color;
        if(z.side>=2)out->b[0x14]=(U8)z.light;
    }
    if(j->mask & K98_TOP)out->b[0x1c]=(U8)(z.top-1);
    return 1;
}
/* Independent last gate, including preservation of side speed, non-color
   modes' palette, indicator flags, debounce, sleep, and all unknown bytes. */
static int zone_allowed(const ZoneJob *j,const Profile *old,const Profile *p) {
    if(!profile_valid(p) || !profile_valid(old))return 0;
    for(U32 i=0;i<PROFILE_SIZE;i++){
        if(old->b[i]==p->b[i])continue;
        if((j->mask & K98_SIDE) && (i==0x12 ||
           (i==0x13 && j->value.side>=4) || (i==0x14 && j->value.side>=2)))continue;
        if(i==0x1c && (j->mask & K98_TOP))continue;
        return 0;
    }
    return 1;
}

#ifndef K98_OFFLINE_TEST
/* Keep the most recent verified pre-change profile, local to this account.
   Never accept a file as data to send to a keyboard. */
static int zone_backup(const Profile *p) {
    static U16 path[1024],tmp[1024];
    static const U16 leaf[]=L"\\K98Native\\zones-before.bin";
    static const U16 stage[]=L"\\K98Native\\zones-before.tmp";
    U32 n=GetEnvironmentVariableW(L"LOCALAPPDATA",path,960);
    if(!n || n>=960)return 0;
    copy_bytes(tmp,path,n*sizeof(U16));
    copy_bytes(tmp+n,stage,sizeof(stage));
    copy_bytes(path+n,leaf,sizeof(leaf));
    Handle f=CreateFileW(tmp,0x40000000u,0,0,2,0x80200080u,0);
    if(f==BAD_HANDLE)return 0;
    U32 done=0;
    int ok=WriteFile(f,p,PROFILE_SIZE,&done,0) && done==PROFILE_SIZE;
    CloseHandle(f);
    if(!ok)return 0;
    f=CreateFileW(tmp,0x80000000u,0,0,3,0x00200000,0);
    if(f==BAD_HANDLE)return 0;
    ok=ReadFile(f,&observed,PROFILE_SIZE,&done,0) && done==PROFILE_SIZE &&
       same(p->b,observed.b,PROFILE_SIZE);
    CloseHandle(f);
    return ok && MoveFileExW(tmp,path,9u);
}
static int zone_exchange(Handle h,int read) {
    if(!h || h!=verified)return 0;
    U8 *p=zone_packet.bytes;
    Sleep(20);
    if(!HidD_SetFeature(h,p,REPORT))return 0;
    if(!read)return 1;
    Sleep(24);
    clear_bytes(p,REPORT);
    p[0]=6;
    return HidD_GetFeature(h,p,REPORT)!=0;
}
#else
/* The synthetic device uses exactly the production parser and planner. */
static struct {
    Profile board,backup;
    unsigned reads,writes,fail_read,alter_read,fail_save,fail_backup,bad_header;
} zone_mock;
static int zone_backup(const Profile *p) {
    copy_bytes(&zone_mock.backup,p,PROFILE_SIZE);
    return !zone_mock.fail_backup;
}
static int zone_exchange(Handle h,int read) {
    U8 *p=zone_packet.bytes;
    if(!h || p[0]!=6 || p[1]!=(read?0x84:4) || !same(p+2,zone_query+2,6))return 0;
    for(U32 i=read?8:136;i<REPORT;i++)if(p[i])return 0;
    if(read){
        if(++zone_mock.reads==zone_mock.fail_read)return 0;
        copy_bytes(p+8,&zone_mock.board,PROFILE_SIZE);
        if(zone_mock.reads==zone_mock.alter_read)p[11]^=1;
        if(zone_mock.bad_header)p[4]=0;
    }else{
        ++zone_mock.writes;
        if(zone_mock.fail_save)return 0;
        copy_bytes(&zone_mock.board,p+8,PROFILE_SIZE);
    }
    return 1;
}
#endif
static int zone_read(Handle h,Profile *p) {
    U8 *buf=zone_packet.bytes;
    clear_bytes(buf,REPORT);
    copy_bytes(buf,zone_query,8);
    if(!zone_exchange(h,1) || !same(buf,zone_query,8))return 0;
    copy_bytes(p,buf+8,PROFILE_SIZE);
    return profile_valid(p);
}
static unsigned zone_apply(Handle h,const ZoneJob *j,K98Stats *stats) {
    if(!zone_read(h,&original) || !zone_read(h,&observed))return Z_READ;
    if(!same(original.b,observed.b,PROFILE_SIZE))return Z_UNSTABLE;
    if(!zone_plan(j,&original,&planned) || !zone_allowed(j,&original,&planned))return Z_INVALID;
    if(same(original.b,planned.b,PROFILE_SIZE))return Z_UNCHANGED;
    if(!zone_backup(&original))return Z_BACKUP;
    if(!zone_read(h,&observed))return Z_READ;
    if(!same(original.b,observed.b,PROFILE_SIZE))return Z_UNSTABLE;
    if(conflict())return Z_CONFLICT;
    if(!claim_zone_job(j))return Z_CANCELLED;
    clear_bytes(zone_packet.bytes,REPORT);
    copy_bytes(zone_packet.bytes,zone_query,8);
    zone_packet.bytes[1]=4;
    copy_bytes(zone_packet.bytes+8,&planned,PROFILE_SIZE);
    if(!zone_exchange(h,0))return Z_WRITE;
    ++stats->zone_writes;
#ifndef K98_OFFLINE_TEST
    Sleep(350);
#endif
    if(!zone_read(h,&observed) || !same(planned.b,observed.b,PROFILE_SIZE) ||
       !zone_read(h,&observed) || !same(planned.b,observed.b,PROFILE_SIZE))return Z_VERIFY;
    return Z_OK;
}
static void run_zone_job(Consumer *c,const ZoneJob *j) {
    /* Re-enumerate even if we already own a stream handle. Recheck the
       model, collection, and uniqueness just before a persistent change. */
    close_keyboard(c);
    unsigned result=Z_CONFLICT;
    if(!conflict()){
        U32 state,error;
        Handle h=open_device(&state,&error);
        result=h?zone_apply(h,j,&c->stats):Z_DEVICE;
        release_device(h);
    }
    claim_zone_job(j); /* retire errors and no-ops without automatic retries */
    c->stats.zone_status=result;
    c->stats.zone_mask=j->mask;
    ++c->stats.zone_events;
    c->open_at=c->check_at=0;
    c->last_start=c->last_end=0;
    c->stats.state=K98_WAITING;
    c->stats.last_error=0;
}
