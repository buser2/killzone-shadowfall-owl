#include "runtime.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
static char mounted[64][2][512];
static unsigned mounts;
int runtime_file_mount(const char *guest,const char *host) {
    snprintf(mounted[mounts][0],512,"%s",guest); snprintf(mounted[mounts][1],512,"%s",host); ++mounts; return 0;
}
typedef int32_t (ABI *Module)(uint16_t);
typedef int32_t (ABI *Init)(const void *,void *);
typedef int32_t (ABI *Param)(uint32_t,int32_t *);
typedef int32_t (ABI *List)(uint32_t,void *,uint32_t,uint32_t *);
typedef int32_t (ABI *Mount)(uint32_t,const void *,char *);
typedef int32_t (ABI *Key)(uint32_t,const void *,void *);
#define GET(t,n) ((t)runtime_content_resolve(n))
int main(int argc,char **argv) {
    Module load=GET(Module,"g8cM39EUZ6o#libSceSysmodule");
    Module loaded=GET(Module,"fMP5NHUOaMk#libSceSysmodule");
    Module unload=GET(Module,"eR2bZFAAU0Q#libSceSysmodule");
    Init init=GET(Init,"R9lA82OraNs#libSceAppContent");
    Param param=GET(Param,"99b82IKXpH4#libSceAppContent");
    List list=GET(List,"xnd8BJzAxmk#libSceAppContent");
    Mount mount=GET(Mount,"VANhIWcqYak#libSceAppContent");
    Key key=GET(Key,"XTWR0UXvcgs#libSceAppContent");
    assert(load && loaded && unload && init && param && list && mount && key);
    assert(!runtime_content_resolve("g8cM39EUZ6o#libkernel"));
    if (argc>1 && !strcmp(argv[1],"--missing")) { load(0xb4); return 99; }
    const uint32_t profile[]={1,13,0x80000000,0,7};
    runtime_content_configure(profile);
    if (argc>1 && !strcmp(argv[1],"--unknown")) {
        /* Other system modules are host-provided: reference counted, independent. */
        assert((uint32_t)loaded(0xb5)==0x805a1001);
        assert(load(0xb5)==0 && loaded(0xb5)==0 && (uint32_t)loaded(0xb4)==0x805a1001);
        assert(unload(0xb5)==0 && (uint32_t)loaded(0xb5)==0x805a1001);
        puts("PASS: independent module references"); return 0;
    }
    assert((uint32_t)loaded(0)==0x805a1000);
    assert((uint32_t)loaded(0xb4)==0x805a1001);
    assert((uint32_t)unload(0xb4)==0x805a1001);
    assert(load(0xb4)==0 && load(0xb4)==0 && loaded(0xb4)==0);
    unsigned char initial[32]={0};
    struct { unsigned char boot[40]; uint32_t canary; } b;
    memset(&b,0xa5,sizeof(b));
    assert((uint32_t)init(NULL,b.boot)==0x80d90002);
    initial[31]=1; assert((uint32_t)init(initial,b.boot)==0x80d90002); initial[31]=0;
    assert(b.boot[0]==0xa5 && init(initial,b.boot)==0);
    for (unsigned i=0;i<40;++i) assert(b.boot[i]==0);
    assert(b.canary==0xa5a5a5a5);
    b.boot[0]=0xcc; assert((uint32_t)init(initial,b.boot)==0x80d90003 && b.boot[0]==0xcc);
    struct { int32_t value; uint32_t canary; } result={-1,0x1234};
    for (unsigned i=0;i<5;++i) {
        assert(param(i,&result.value)==0 && (uint32_t)result.value==profile[i]);
        assert(result.canary==0x1234);
    }
    result.value=77;
    assert((uint32_t)param(5,&result.value)==0x80d90002 && result.value==77);
    assert((uint32_t)param(0,NULL)==0x80d90002);
    unsigned char entries[48]; memset(entries,0xaa,sizeof(entries));
    struct { uint32_t hits,canary; } h={99,0xabcdef};
    assert(list(0,NULL,0,&h.hits)==0 && h.hits==0 && h.canary==0xabcdef);
    assert(list(0,entries,2,&h.hits)==0 && h.hits==0);
    for (unsigned i=0;i<sizeof(entries);++i) assert(entries[i]==0xaa);
    assert((uint32_t)list(0,NULL,0,NULL)==0x80d90002);
    assert(unload(0xb4)==0 && loaded(0xb4)==0);
    assert((uint32_t)init(initial,b.boot)==0x80d90003);
    assert(unload(0xb4)==0 && (uint32_t)loaded(0xb4)==0x805a1001);
    assert(load(0xb4)==0 && init(initial,b.boot)==0 && unload(0xb4)==0);
    /* Add-ons of a --dlc list (the key is a made-up one). */
    assert(load(0xb4)==0 && init(initial,b.boot)==0);
    const char *listing="content-test-dlc.txt";
    assert(runtime_content_load_addons("no-such-file")==-1);
    FILE *f=fopen(listing,"wb");
    assert(f);
    fputs("0\tTESTPACK00000001\t4\t000102030405060708090A0B0C0D0E0F\tsome folder\n"
          "0\tTESTLICENCE00002\t0\t-\tother\n"
          "1\tTESTPACK00000003\t4\t-\tthird\n"
          "broken line\n",f);
    fclose(f);
    assert(runtime_content_load_addons(listing)==3);
    remove(listing);
    h.hits=99; assert(list(0,NULL,0,&h.hits)==0 && h.hits==2);
    h.hits=99; assert(list(2,entries,2,&h.hits)==0 && h.hits==0);
    memset(entries,0xaa,sizeof(entries));
    assert(list(0,entries,1,&h.hits)==0 && h.hits==1);
    assert(!strcmp((char *)entries,"TESTPACK00000001") && entries[20]==4 && entries[21]==0);
    for (unsigned i=24;i<sizeof(entries);++i) assert(entries[i]==0xaa);
    char point[16]; unsigned char value[16];
    assert((uint32_t)mount(0,"TESTPACK00000009",point)==0x80d90005);
    assert((uint32_t)mount(0,"TESTLICENCE00002",point)==0x80d90005);
    assert((uint32_t)mount(1,"TESTPACK00000001",point)==0x80d90005);
    assert(mount(0,"TESTPACK00000001",point)==0 && !strcmp(point,"/addcont0"));
    assert(mounts==1 && !strcmp(mounted[0][0],"/addcont0") && !strcmp(mounted[0][1],"some folder"));
    assert(key(0,"TESTPACK00000001",value)==0);
    for (unsigned i=0;i<16;++i) assert(value[i]==i);
    assert(key(0,"TESTLICENCE00002",value)==0 && value[0]==0 && value[15]==0);
    assert((uint32_t)key(0,"TESTPACK00000009",value)==0x80d90007);
    assert((uint32_t)key(0,NULL,value)==0x80d90002);
    puts("PASS: AppContent lifecycle, profile, output boundaries and add-ons");
    return 0;
}
