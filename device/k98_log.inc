/* Worker-only diagnostic records. No frame contents or input events are logged.
   Appending stops at 1 MiB. Diagnostics are disabled in the offline test. */
#ifndef K98_OFFLINE_TEST
static U16 log_path[1024];
static char log_line[512];
static void setup_log(void) {
    static const U16 dir[]=L"\\K98Native";
    static const U16 leaf[]=L"\\native.log";
    U32 len=GetEnvironmentVariableW(L"LOCALAPPDATA",log_path,960);
    if(!len || len>=960) { log_path[0]=0; return; }
    copy_bytes(log_path+len,dir,sizeof(dir));
    CreateDirectoryW(log_path,0);
    copy_bytes(log_path+len+sizeof(dir)/sizeof(U16)-1,leaf,sizeof(leaf));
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
    if(GetFileSizeEx(file,&size) && size<1024*1024) {
        static TimeFields t;
        GetLocalTime(&t);
        char *p=append_number(log_line,t.year,4);
        *p++='-'; p=append_number(p,t.month,2);
        *p++='-'; p=append_number(p,t.day,2);
        *p++=' '; p=append_number(p,t.hour,2);
        *p++=':'; p=append_number(p,t.minute,2);
        *p++=':'; p=append_number(p,t.second,2);
        *p++='.'; p=append_number(p,t.ms,3);
        p=append_text(p," K98");
#define FIELD(k,v) p=append_number(append_text(p," " k "="),s->v,1)
        FIELD("state",state); FIELD("err",last_error);
        FIELD("kind",source_kind); FIELD("gen",generation); FIELD("skip",skipped_black);
        FIELD("rx",received); FIELD("processed",processed);
        FIELD("tx",sent); FIELD("blackTx",black_sent);
        FIELD("sourceLit",source_lit); FIELD("usbLit",usb_lit);
        FIELD("gapMs",last_gap_ms); FIELD("maxGapMs",max_gap_ms);
        FIELD("usbUs",transfer_us);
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
