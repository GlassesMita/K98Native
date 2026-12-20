#pragma once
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
