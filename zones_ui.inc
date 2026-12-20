/* Wallpaper Engine's plugin panel persists each combo's numeric value.
   Selection changes arrive immediately. Do not treat the startup snapshot
   or the UI adding its defaults as an instruction to save a profile. */
#include "device/json.inc"
#define ZOPT(n,label) "{\"value\":" #n ",\"label\":\"" label "\"}"
#define ZMODES "[" ZOPT(0,"保持不变") "," ZOPT(1,"关闭") "," ZOPT(2,"流光") "," \
               ZOPT(3,"霓虹") "," ZOPT(4,"常亮") "," ZOPT(5,"呼吸") "]"
#define ZONE_UI ",{}," \
    "{\"name\":\"k98side\",\"label\":\"两侧灯带\",\"type\":\"combo\",\"default\":0,\"options\":" ZMODES "}," \
    "{\"name\":\"k98color\",\"label\":\"侧灯颜色\",\"type\":\"combo\",\"default\":2," \
    "\"condition\":\"k98side == 4 || k98side == 5\",\"options\":[" \
    ZOPT(0,"红色") "," ZOPT(1,"绿色") "," ZOPT(2,"蓝色") "," ZOPT(3,"黄色") "," \
    ZOPT(4,"紫色") "," ZOPT(5,"青色") "," ZOPT(6,"白色") "]}," \
    "{\"name\":\"k98light\",\"label\":\"侧灯亮度\",\"type\":\"combo\",\"default\":2," \
    "\"condition\":\"k98side > 1\",\"options\":[" ZOPT(1,"低") "," ZOPT(2,"中") "," \
    ZOPT(3,"高") "," ZOPT(4,"最高") "]}," \
    "{\"name\":\"k98top\",\"label\":\"右上角氛围灯\",\"type\":\"combo\",\"default\":0,\"options\":" ZMODES "}"

static K98Zones selectedZones;
static int zonesInitialized;
/* Numeric dropdowns only. Reject quoted numbers, booleans, fractions,
   negative numbers and out-of-range values. Allow JSON 1.0 for 1. */
static int choice(const char *json,const char *key,int lower,int upper,int missing){
    const char *s=member(json,key);
    if(!s)return missing;
    if(*s<'0' || *s>'9')return -1;
    int n=*s++-'0';
    if(*s=='.'){
        if(*++s!='0')return -1;
        while(*s=='0')++s;
    }
    s=ws(s);
    if((*s!=',' && *s!='}') || n<lower || n>upper)return -1;
    return n;
}
static void zoneSettings(const char *json){
    if(!json || *ws(json)!='{')return;
    int side=choice(json,"k98side",0,5,0);
    int color=choice(json,"k98color",0,6,2);
    int light=choice(json,"k98light",1,4,2);
    int top=choice(json,"k98top",0,5,0);
    if(side<0 || color<0 || light<0 || top<0)return;
    K98Zones z={(unsigned)side,(unsigned)color,(unsigned)light,(unsigned)top};
    unsigned mask=0;
    if(z.side!=selectedZones.side ||
       (z.side>=2 && z.light!=selectedZones.light) ||
       (z.side>=4 && z.color!=selectedZones.color))mask|=K98_SIDE;
    if(z.top!=selectedZones.top)mask|=K98_TOP;
    if(zonesInitialized && mask)k98_zones(z,mask);
    zonesInitialized=1;
    selectedZones=z;
}
