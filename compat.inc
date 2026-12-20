/* Conservative fallback for an unknown x64 patch of Wallpaper Engine.
   A compatibility fingerprint, not a signature or proof of binary safety.
   Read files only during initialization. Never load or call the bundled DLL. */
static int compat_has(const U8 *data,U32 size,const char *text,U32 len){
    if(len>size)return 0;
    for(U32 i=0;i<=size-len;i++){
        if(data[i]!=(U8)text[0])continue;
        U32 j=1;
        while(j<len && data[i+j]==(U8)text[j])j++;
        if(j==len)return 1;
    }
    return 0;
}
static int compat_host(const U8 *data,U32 size){
    /* Search the host's read-only section for all three NUL-terminated names. */
    if(size<0x400 || *(const U16*)(data+0x54)!=0xF0)return 0;
    U32 count=*(const U16*)(data+0x46);
    if(count>(0x400-0x148)/40)return 0;
    for(U32 i=0;i<count;i++){
        const U8 *s=data+0x148+i*40;
        if(!compat_has(s,7,".rdata",7))continue;
        U32 off=*(const U32*)(s+20),n=*(const U32*)(s+16);
        if(off>size || n>size-off)return 0;
        return compat_has(data+off,n,"pluginAlphaDev0008",sizeof("pluginAlphaDev0008"))
            && compat_has(data+off,n,"GetWPExtPluginVersion",sizeof("GetWPExtPluginVersion"))
            && compat_has(data+off,n,"CreateWPExtPlugin",sizeof("CreateWPExtPlugin"));
    }
    return 0;
}
static int compat_led(U8 *data,U32 size){
    /* SHA-256 of raw [0x148,0x91130) on 2.9.50 and 2.9.74. This range
       includes the section table, complete .text, interface version string,
       plugin and wallpaper vtables. Timestamps/debug IDs and certificate
       records outside these bounds can change without invalidating the ABI. */
    static const U8 expected[32]={
        0xFE,0x41,0x97,0x6C,0x99,0x03,0x86,0xA6,0x71,0xE5,0xE6,0x8A,0xE8,0x82,0xEC,0x70,
        0xA1,0x5A,0x7D,0xCB,0xD3,0x55,0x44,0x25,0x4C,0x2B,0xB6,0xA5,0xA5,0x1D,0x95,0xB3
    };
    if(size<0xA3A00 || *(U16*)(data+0x46)!=7 || *(U16*)(data+0x54)!=0xF0 ||
       !(*(U16*)(data+0x56)&0x2000) || *(U64*)(data+0x70)!=0x180000000ull ||
       *(U32*)(data+0x90)!=0xA9000)return 0;
    Handle alg=0;
    if(BCryptOpenAlgorithmProvider(&alg,L"SHA256",0,0)!=0)return 0;
    U8 *digest=data+size; /* Private read buffer reserves 32 extra bytes. */
    long status=BCryptHash(alg,0,0,data+0x148,0x91130-0x148,digest,32);
    BCryptCloseAlgorithmProvider(alg,0);
    if(status!=0)return 0;
    for(unsigned i=0;i<sizeof(expected);i++)if(expected[i]!=digest[i])return 0;
    return 1;
}
static int compat_file(const U16 *path,int led){
    Handle f=CreateFileW(path,0x80000000u,5,0,3,0x00200000,0);
    if(f==BAD_HANDLE)return 0;
    I64 size=0;
    int ok=0;
    if(GetFileSizeEx(f,&size) && size>=0x400 && size<=(led?4:32)*1024*1024){
        U8 *b=(U8*)HeapAlloc(GetProcessHeap(),0,(U64)size+32);
        U32 n=0;
        if(b){
            if(ReadFile(f,b,(U32)size,&n,0) && n==(U32)size &&
               *(U16*)b==0x5A4D && *(U32*)(b+60)==0x40 && *(U32*)(b+0x40)==0x4550 &&
               *(U16*)(b+0x44)==0x8664 && *(U16*)(b+0x58)==0x20B)
                ok=led?compat_led(b,n):compat_host(b,n);
            HeapFree(GetProcessHeap(),0,b);
        }
    }
    CloseHandle(f);
    return ok;
}
static int compat_pair(U16 *path,U32 n,U32 capacity){
    static const U16 exe[]=L"wallpaper64.exe";
    static const U16 rel[]=L"plugins\\led\\ledextensions64.dll";
    if(!n || n>=capacity)return 0;
    U32 start=n;
    while(start && path[start-1]!='\\' && path[start-1]!='/')start--;
    if(!start || n-start!=sizeof(exe)/sizeof(U16)-1 ||
       capacity-start<sizeof(rel)/sizeof(U16))return 0;
    for(U32 i=0;i<n-start;i++){
        U16 ch=path[start+i];
        if(ch>='A' && ch<='Z')ch+=32;
        if(ch!=exe[i])return 0;
    }
    if(!compat_file(path,0))return 0;
    for(U32 i=0;i<sizeof(rel)/sizeof(U16);i++)path[start+i]=rel[i];
    return compat_file(path,1);
}
static int k98_compatible_update(void){
    enum { CAP=32768 };
    U16 *path=(U16*)HeapAlloc(GetProcessHeap(),0,CAP*sizeof(U16));
    if(!path)return 0;
    int ok=compat_pair(path,GetModuleFileNameW(0,path,CAP),CAP);
    HeapFree(GetProcessHeap(),0,path);
    return ok;
}
