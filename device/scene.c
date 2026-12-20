/* Resolve the audio flag on the audio thread only. The renderer publishes
   the monitor number. Never execute a wallpaper or log paths/user names. */
#include "k98_win.h"
#include "scene.h"

static const char *ws(const char *s){
    if(s)while(*s==' '||*s=='\n'||*s=='\r'||*s=='\t')s++;
    return s;
}
static const char *after_string(const char *s){
    if(*s!='"')return 0;
    while(*++s){
        if(*s=='"')return s+1;
        if(*s=='\\' && !*++s)return 0;
    }
    return 0;
}
static const char *skip_value(const char *s){
    unsigned depth=0;
    while(*s){
        if(*s=='"'){
            s=after_string(s);
            if(!s)return 0;
            continue;
        }
        if(*s=='[' || *s=='{')depth++;
        else if(*s==']'||*s=='}'){
            if(!depth)return s;
            depth--;
        }else if(!depth && *s==',')return s;
        s++;
    }
    return 0;
}
/* Look up a direct child, never a similarly named field in another profile. */
static const char *member(const char *s,const char *name){
    s=ws(s);
    if(!s || *s!='{')return 0;
    s=ws(s+1);
    while(s && *s=='"'){
        const char *end=after_string(s);
        if(!end || *(end=ws(end))!=':')return 0;
        const char *key=name;
        ++s;
        while(*key && *key==*s){key++;s++;}
        const char *v=ws(end+1);
        if(!*key && *s=='"')return v;
        s=skip_value(v);
        if(!s || *s!=',')return 0;
        s=ws(s+1);
    }
    return 0;
}
static int get_string(const char *s,char *dst,unsigned cap){
    if(!s || *s!='"')return 0;
    unsigned n=0;
    while(*++s && *s!='"'){
        if(*s=='\\'){
            ++s;
            if(*s!='\\' && *s!='/' && *s!='"')return 0;
        }
        if(n+1>=cap || (U8)*s<32)return 0;
        dst[n++]=*s;
    }
    dst[n]=0;
    return *s=='"' && n>0;
}
static int supports_audio(const char *s){
    const char *flag=member(member(s,"general"),"supportsaudioprocessing");
    if(!flag || flag[0]!='t'||flag[1]!='r'||flag[2]!='u'||flag[3]!='e')return 0;
    const char *end=ws(flag+4);
    return *end==',' || *end=='}';
}
static int number(const char *s){
    const char *key="Monitor";
    if(!s)return -1;
    while(*key)if(*key++!=*s++)return -1;
    if(*s<'0'||*s>'9')return -1;
    int n=0;
    do{
        n=n*10+(*s++-'0');
        if(n>99)return -1;
    }while(*s>='0' && *s<='9');
    return *s?-1:n;
}
static const char *selected(const char *config,const char *user,int monitor){
    const char *general=member(member(config,user),"general");
    const char *wc=member(general,"wallpaperconfig");
    const char *entries=member(wc,"selectedwallpapers");
    static char source[32],key[12]="Monitor";
    int mirror=-1;
    if(get_string(member(member(wc,"profile"),"source"),source,sizeof(source)))
        mirror=number(source);
    const char *mode=member(wc,"layout");
    if(mode && *mode=='2' && (*ws(mode+1)==',' || *ws(mode+1)=='}')){
        if(mirror<0)return 0;
        monitor=mirror;
    }
    if(monitor<0 || monitor>99)return 0;
    if(monitor>=10){
        key[7]=(char)('0'+monitor/10);key[8]=(char)('0'+monitor%10);
    }else{
        key[7]=(char)('0'+monitor);key[8]=0;
    }
    return member(member(entries,key),"file");
}

#ifndef K98_SCENE_TEST
enum { CAP=4096 };
static U16 config_path[CAP], project_path[CAP],account[256],drive[4];
static char user[1024],path[CAP*3];
static void *monitor_lock;
static int current=-1;
static U32 generation;

void k98_scene_select(const char *monitor){
    int next=number(monitor);
    AcquireSRWLockExclusive(&monitor_lock);
    current=next;
    ++generation;
    ReleaseSRWLockExclusive(&monitor_lock);
}
static char *read_json(const U16 *file,U32 limit){
    Handle h=CreateFileW(file,0x80000000u,7,0,3,0x00200000,0);
    if(h==BAD_HANDLE)return 0;
    I64 size=0;
    char *b=0;
    if(GetFileSizeEx(h,&size) && size>1 && size<=limit){
        b=(char*)HeapAlloc(GetProcessHeap(),8,(U64)size+4);
        U32 n=0;
        if(b && (!ReadFile(h,b,(U32)size,&n,0)||n!=(U32)size)){
            HeapFree(GetProcessHeap(),0,b);
            b=0;
        }
        if(b && (U8)b[0]==0xef && (U8)b[1]==0xbb && (U8)b[2]==0xbf)
            b[0]=b[1]=b[2]=' ';
    }
    CloseHandle(h);
    return b;
}
static int locate_config(void){
    static const U16 leaf[]=L"config.json";
    U32 n=GetModuleFileNameW(0,config_path,CAP);
    if(!n || n>=CAP)return 0;
    while(n && config_path[n-1]!='\\' && config_path[n-1]!='/')n--;
    if(!n || n+sizeof(leaf)/2>CAP)return 0;
    for(U32 i=0;i<sizeof(leaf)/2;i++)config_path[n+i]=leaf[i];
    n=GetEnvironmentVariableW(L"USERNAME",account,256);
    return n>0 && n<256 && WideCharToMultiByte(65001,0,account,-1,user,sizeof(user),0,0)>0;
}
static int resolve_project(int monitor){
    char *json=read_json(config_path,16u*1024*1024);
    if(!json)return 0;
    int ok=get_string(selected(json,user,monitor),path,sizeof(path));
    HeapFree(GetProcessHeap(),0,json);
    if(!ok || !((path[0]>='A'&&path[0]<='Z')||(path[0]>='a'&&path[0]<='z')) ||
       path[1]!=':' || (path[2]!='/' && path[2]!='\\'))return 0;
    drive[0]=(U16)path[0];drive[1]=':';drive[2]='\\';
    if(GetDriveTypeW(drive)!=3)return 0; /* local fixed disks only */
    unsigned end=0;
    for(unsigned i=2;path[i];i++){
        if(path[i]==':')return 0;
        if(path[i]=='\\' || path[i]=='/'){
            path[i]='\\';end=i+1;
            if(path[end]=='.' && path[end+1]=='.')return 0;
        }
    }
    if(end<3 || end+sizeof("project.json")>sizeof(path))return 0;
    for(U32 i=0;i<sizeof("project.json");i++)path[end+i]="project.json"[i];
    return MultiByteToWideChar(65001,8,path,-1,project_path,CAP)>0;
}
static U64 stamp(const U16 *file){
    static U32 info[9];
    if(!GetFileAttributesExW(file,0,info) || (info[0]&0x410u))return 0;
    return ((U64)info[6]<<32)|info[5];
}
int k98_scene_active(void){
    static U32 checked,seen;
    static U64 configStamp,projectStamp;
    static int cached;
    AcquireSRWLockExclusive(&monitor_lock);
    int monitor=current;
    U32 gen=generation;
    ReleaseSRWLockExclusive(&monitor_lock);
    U32 now=GetTickCount();
    if(gen==seen && now-checked<500)return cached;
    checked=now;
    if(!config_path[0] && !locate_config()){config_path[0]=0;return cached=0;}
    U64 cfg=stamp(config_path);
    if(!cfg || cfg!=configStamp || gen!=seen){
        seen=gen;
        configStamp=projectStamp=0;
        if(!cfg || !resolve_project(monitor))return cached=0;
        configStamp=cfg;
    }
    U64 proj=stamp(project_path);
    if(proj && proj==projectStamp)return cached;
    projectStamp=0;
    if(!proj)return cached=0;
    char *meta=read_json(project_path,4u*1024*1024);
    if(!meta)return cached=0;
    cached=supports_audio(meta);
    HeapFree(GetProcessHeap(),0,meta);
    projectStamp=proj;
    return cached;
}
#endif
