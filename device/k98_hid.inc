/* Single worker owns the handle. Adapted from 2.1 Keyboard.cs and Device/K98.c.
   No input-report path, driver hook or firmware write. Profile changes are isolated in k98_zones.inc. */
#ifndef K98_OFFLINE_TEST
static U32 last_error(void) {
    U32 e=GetLastError();
    return e?e:31;
}
#endif
static U32 idle_ms(void) {
#ifdef K98_OFFLINE_TEST
    return 1000;
#else
    InputStamp last={sizeof(InputStamp),0};
    if(!GetLastInputInfo(&last)) return 0;
    U32 elapsed=GetTickCount()-last.tick;
    return elapsed>0x7fffffff?0:elapsed;
#endif
}
#ifndef K98_OFFLINE_TEST
static Handle verified;
static ProcessInfo process_info;
static U16 caps[32];
static Frame probe_reply;

static int equal_ascii(U16 a,U16 b) {
    if(a>='A' && a<='Z') a+=32;
    if(b>='A' && b<='Z') b+=32;
    return a==b;
}
static int matches(const U16 *s,const U16 *part,int exact) {
    U32 i=0;
    while(part[i]) {
        if(!s[i] || !equal_ascii(s[i],part[i])) return 0;
        i++;
    }
    return !exact || !s[i];
}
static int conflict(void) {
    Handle snap=CreateToolhelp32Snapshot(2,0);
    if(snap==BAD_HANDLE) return 1;
    process_info.size=sizeof(process_info);
    int block=1;
    if(Process32FirstW(snap,&process_info)) {
        block=0;
        do {
            if(matches(process_info.name,L"OemDrv.exe",1) ||
               matches(process_info.name,L"K98Bridge.exe",1)) {
                block=1;
                break;
            }
        } while(Process32NextW(snap,&process_info));
    }
    CloseHandle(snap);
    return block;
}
static int valid_caps(Handle h) {
    static HidAttr a={sizeof(HidAttr),0,0,0};
    void *data=0;
    if(!HidD_GetAttributes(h,&a) || a.vid!=0x258a || a.pid!=0x010c ||
       !HidD_GetPreparsedData(h,&data)) return 0;
    int ok=HidP_GetCaps(data,caps)==0x110000 &&
           caps[0]==1 && caps[1]==0xff00 && caps[4]==REPORT;
    HidD_FreePreparsedData(data);
    return ok;
}
static U32 probe(Handle h) {
    static const U8 id[]={6,0x82,1,0,1,0,6,0,3,0,0,0,2,0x12};
    U8 *buf=probe_reply.bytes;
    clear_bytes(buf,REPORT);
    copy_bytes(buf,id,8);
    if(!HidD_SetFeature(h,buf,REPORT)) return last_error();
    Sleep(24);
    clear_bytes(buf,REPORT);
    buf[0]=6;
    if(!HidD_GetFeature(h,buf,REPORT)) return last_error();
    if(!same(buf,id,sizeof(id))) return 13;
    verified=h;
    return 0;
}
static Handle open_device(U32 *state,U32 *error) {
    static Guid guid;
    U32 count=0,found=0;
    Handle h=0;
    *state=K98_IO_ERROR;
    *error=31;
    HidD_GetHidGuid(&guid);
    if(CM_Get_Device_Interface_List_SizeW(&count,&guid,0,0)!=0 ||
       !count || count>4000000) return 0;
    U16 *list=(U16*)HeapAlloc(GetProcessHeap(),8,((U64)count+2)*sizeof(U16));
    if(!list) { *error=8; return 0; }
    if(CM_Get_Device_Interface_ListW(&guid,0,list,count,0)==0) {
        U16 *selected=0;
        for(U16 *p=list;*p;p++) {
            if(matches(p,L"\\\\?\\HID#VID_258A&PID_010C&MI_01&COL06#",0)) {
                selected=p;
                ++found;
            }
            while(*p) p++;
        }
        if(found==1) {
            h=CreateFileW(selected,0xc0000000u,3,0,3,0,0);
            if(h==BAD_HANDLE) { *error=last_error(); h=0; }
        } else {
            *state=found?K98_MULTIPLE:K98_NO_DEVICE;
            *error=0;
        }
    }
    HeapFree(GetProcessHeap(),0,list);
    if(!h) return 0;
    *error=valid_caps(h)?probe(h):13;
    if(*error) {
        if(*error==13) *state=K98_WRONG_DEVICE;
        CloseHandle(h);
        return 0;
    }
    *state=K98_WAITING;
    return h;
}
static void release_device(Handle h) {
    if(h==verified) verified=0;
    if(h) CloseHandle(h);
}
static U32 send_device(Handle h,Frame *f,U32 elapsed,int unchanged) {
    U8 *buf=f->bytes;
    if(!h || h!=verified) return 6;
    if(!same(buf,rgb_header,sizeof(rgb_header))) return 87;
    for(U32 i=END;i<REPORT;i++) if(buf[i]) return 87;
    if(elapsed<interval_ms(idle_ms(),unchanged)) return 1237;
    return HidD_SetFeature(h,buf,REPORT)?0:last_error();
}
#else
/* Test driver entirely replaces the HID and process enumeration code. */
static int conflict(void) { return 0; }
static Handle open_device(U32 *state,U32 *error) {
    *state=K98_WAITING;
    *error=0;
    return (Handle)(U64)1;
}
static void release_device(Handle h) { (void)h; }
static U32 send_device(Handle h,Frame *f,U32 elapsed,int unchanged) {
    if(!h || !same(f->bytes,rgb_header,8)) return 87;
    if(elapsed<interval_ms(idle_ms(),unchanged)) return 1237;
    Sleep(12);
    return 0;
}
#endif
