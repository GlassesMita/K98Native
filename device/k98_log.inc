/* Worker-only diagnostic records. No frame contents or input events are logged.
   Keep the current log and one 1 MiB backup. Never truncate on move failure. */
#ifndef K98_OFFLINE_TEST
static U16 log_path[1024],previous_path[1024];
static char log_line[512];
static void setup_log(void) {
    static const U16 dir[]=L"\\K98Native";
    static const U16 leaf[]=L"\\native.log";
    static const U16 backup[]=L"\\native.previous.log";
    U32 len=GetEnvironmentVariableW(L"LOCALAPPDATA",log_path,960);
    if(!len || len>=960) { log_path[0]=0; return; }
    copy_bytes(log_path+len,dir,sizeof(dir));
    CreateDirectoryW(log_path,0);
    U32 prefix=len+(U32)(sizeof(dir)/sizeof(U16))-1;
    copy_bytes(previous_path,log_path,prefix*(U32)sizeof(U16));
    copy_bytes(previous_path+prefix,backup,sizeof(backup));
    copy_bytes(log_path+prefix,leaf,sizeof(leaf));
}
static char *append_text(char *p,const char *s) {
    while(*s && p<log_line+500) *p++=*s++;
    return p;
}
static char *append_number(char *p,U32 v,U32 digits) {
    U32 pow=1;
    for(U32 i=1;i<digits || v/pow>=10;i++) pow*=10;
    do {
        if(p<log_line+500) *p++=(char)('0'+(v/pow)%10);
        pow/=10;
    } while(pow);
    return p;
}
static void log_stats(const K98Stats *s) {
    if(!log_path[0]) return;
    Handle file=CreateFileW(log_path,0x80000004u,7,0,4,0x00200000,0);
    if(file==BAD_HANDLE) return;
    I64 size;
    if(!GetFileSizeEx(file,&size)) { CloseHandle(file); return; }
    if(size>=1024*1024) {
        CloseHandle(file);
        if(!MoveFileExW(log_path,previous_path,1u)) return; /* REPLACE_EXISTING */
        file=CreateFileW(log_path,0x80000004u,7,0,1,0x00200000,0); /* CREATE_NEW */
        if(file==BAD_HANDLE) return;
    }
    {
        static TimeFields t;
        GetLocalTime(&t);
        char *p=append_number(log_line,t.year,4);
        *p++='-'; p=append_number(p,t.month,2);
        *p++='-'; p=append_number(p,t.day,2);
        *p++=' '; p=append_number(p,t.hour,2);
        *p++=':'; p=append_number(p,t.minute,2);
        *p++=':'; p=append_number(p,t.second,2);
        *p++='.'; p=append_number(p,t.ms,3);
        p=append_text(p," K98 v=" K98_VERSION);
#define FIELD(k,v) p=append_number(append_text(p," " k "="),s->v,1)
        FIELD("state",state); FIELD("err",last_error);
        FIELD("kind",source_kind); FIELD("gen",generation); FIELD("skip",skipped_black);
        FIELD("audio",audio_status);
        FIELD("rx",received); FIELD("processed",processed);
        FIELD("tx",sent); FIELD("blackTx",black_sent);
        FIELD("sourceLit",source_lit); FIELD("usbLit",usb_lit);
        FIELD("gapMs",last_gap_ms); FIELD("maxGapMs",max_gap_ms);
        FIELD("usbUs",transfer_us);
        FIELD("zones",zone_mask); FIELD("zoneStatus",zone_status);
        FIELD("zoneWrites",zone_writes); FIELD("zoneEvents",zone_events);
#undef FIELD
        *p++='\r'; *p++='\n';
        U32 written;
        WriteFile(file,log_line,(U32)(p-log_line),&written,0);
    }
    CloseHandle(file);
}
#else
static void setup_log(void) {}
static void log_stats(const K98Stats *s) { (void)s; }
#endif
