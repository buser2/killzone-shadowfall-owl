/* Offline AppContent provider for the configured base-game profile.
 * Add-ons: only the ones listed by --dlc (run.py, from the player's DLC folders, scripts/dlc_scan.py)
 * are reported, mounted read-only from their own folder and given the entitlement key the game's own
 * data names for them (scripts/dlc_keys.py). Without that list the game has no add-on. No downloads,
 * no license files are read. */
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define INVALID_ID ((int32_t)0x805a1000)
#define NOT_LOADED ((int32_t)0x805a1001)
#define PARAMETER ((int32_t)0x80d90002)
#define BUSY ((int32_t)0x80d90003)
#define NOT_FOUND ((int32_t)0x80d90005)
#define MOUNT_FULL ((int32_t)0x80d90006)
#define NO_ENTITLEMENT ((int32_t)0x80d90007)
#define INSTALLED 4 /* download status; 0 is a license without data */
#define MAX_ADDONS 96
typedef struct { uint32_t service,status; char label[17]; uint8_t key[16]; char path[512]; } AddOn;
static AddOn addons[MAX_ADDONS];
static unsigned addon_count;
static unsigned refs, initialized, configured;
static uint32_t parameters[5];
static unsigned queries, lists;
void runtime_content_configure(const uint32_t values[5]) {
    if (refs || initialized || (values[0]!=1 && values[0]!=3)) {
        fputs("ERROR: invalid or late content profile\n",stderr); exit(1);
    }
    memcpy(parameters,values,sizeof(parameters)); configured=1;
}
static int hex_digit(char c) {
    return c>='0'&&c<='9' ? c-'0' : c>='A'&&c<='F' ? c-'A'+10 : c>='a'&&c<='f' ? c-'a'+10 : -1;
}
/* One add-on per line: service label, entitlement label, status, key (32 hex digits or "-") and
 * folder, separated by tabs. Returns how many were loaded, -1 when the file cannot be read. */
int runtime_content_load_addons(const char *listing) {
    FILE *file=fopen(listing,"rb");
    if (!file) return -1;
    char line[1024];
    addon_count=0;
    while (addon_count<MAX_ADDONS && fgets(line,sizeof(line),file)) {
        AddOn *a=&addons[addon_count];
        char *field[5], *p=line;
        line[strcspn(line,"\r\n")]=0;
        unsigned n=0;
        while (n<5) {
            field[n++]=p;
            char *tab=n<5 ? strchr(p,'\t') : NULL;
            if (!tab) break;
            *tab=0; p=tab+1;
        }
        if (n!=5 || !field[1][0] || strlen(field[1])>16 || !field[4][0] || strlen(field[4])>=sizeof(a->path)) {
            if (line[0]) fprintf(stderr,"Runtime: AppContent add-on line ignored: %s\n",line);
            continue;
        }
        memset(a,0,sizeof(*a));
        a->service=(uint32_t)strtoul(field[0],NULL,10);
        a->status=(uint32_t)strtoul(field[2],NULL,10);
        memcpy(a->label,field[1],strlen(field[1]));
        memcpy(a->path,field[4],strlen(field[4]));
        if (strlen(field[3])==32)
            for (unsigned i=0;i<16;++i) {
                int high=hex_digit(field[3][2*i]), low=hex_digit(field[3][2*i+1]);
                if (high<0 || low<0) { memset(a->key,0,sizeof(a->key)); break; }
                a->key[i]=(uint8_t)(high<<4|low);
            }
        ++addon_count;
    }
    fclose(file);
    printf("Runtime: AppContent has %u add-on(s) from the DLC folders\n",addon_count);
    return (int)addon_count;
}
/* The game's label: SceNpUnifiedEntitlementLabel, 16 characters and a terminator. */
static const AddOn *find_addon(uint32_t service,const char *label) {
    for (unsigned i=0;i<addon_count;++i)
        if (addons[i].service==service && !strncmp(addons[i].label,label,16)) return &addons[i];
    return NULL;
}
static void require_provider(void) {
    if (!configured) { fputs("STOP: AppContent needs --content-profile\n",stderr); exit(21); }
}
/* System modules: every library this eboot imports is provided by the host
 * runtime, so loading one only tracks a reference count. AppContent (0xb4)
 * additionally requires the configured content profile. */
static unsigned module_refs[0x10000];
static ABI int32_t module_load(uint16_t id) {
    if (!id) return INVALID_ID;
    if (id==0xb4) require_provider();
    if (module_refs[id]==UINT32_MAX) { fputs("STOP: module reference overflow\n",stderr); exit(21); }
    ++module_refs[id];
    if (id==0xb4) { refs=module_refs[id]; printf("Runtime: AppContent host provider loaded; references=%u\n",refs); }
    else printf("Runtime: system module 0x%x loaded (host implementation)\n",id);
    return 0;
}
static ABI int32_t module_loaded(uint16_t id) {
    if (!id) return INVALID_ID;
    return module_refs[id] ? 0 : NOT_LOADED;
}
static ABI int32_t module_unload(uint16_t id) {
    int32_t result=module_loaded(id);
    if (result) return result;
    --module_refs[id];
    if (id==0xb4) { refs=module_refs[id]; if (!refs) initialized=0; }
    return 0;
}
static void require_loaded(void) {
    require_provider();
    if (!refs) { fputs("STOP: AppContent called before module load\n",stderr); exit(21); }
}
static ABI int32_t content_init(const unsigned char *init,unsigned char *boot) {
    require_loaded();
    if (!init || !boot) return PARAMETER;
    if (initialized) return BUSY;
    /* Only the reserved-zero init profile is implemented. */
    for (unsigned i=0;i<32;++i) if (init[i]) return PARAMETER;
    memset(boot,0,40); initialized=1;
    if (addon_count) printf("Runtime: AppContent initialized; offline profile, %u add-on(s) available\n",addon_count);
    else puts("Runtime: AppContent initialized; offline base-game profile, no mounted add-ons");
    return 0;
}
static void require_initialized(void) {
    require_loaded();
    if (!initialized) { fputs("STOP: AppContent query before initialization\n",stderr); exit(21); }
}
static ABI int32_t param_int(uint32_t id,int32_t *out) {
    require_initialized();
    if (id>4 || !out) return PARAMETER;
    memcpy(out,&parameters[id],4); ++queries;
    printf("Runtime: AppContent parameter %u = %d\n",id,*out);
    return 0;
}
/* SceAppContentAddcontInfo: the label (17 bytes, 3 of padding) and the download status. */
typedef struct { char label[20]; uint32_t status; } AddOnInfo;
_Static_assert(sizeof(AddOnInfo)==24,"SceAppContentAddcontInfo layout");
static ABI int32_t addon_list(uint32_t service,void *list,uint32_t capacity,uint32_t *hits) {
    require_initialized();
    if ((!capacity || !list) && !hits) return PARAMETER;
    int fill=list && capacity;
    uint32_t total=0, written=0;
    for (unsigned i=0;i<addon_count;++i) {
        if (addons[i].service!=service) continue;
        ++total;
        if (!fill || written==capacity) continue;
        AddOnInfo info={{0},addons[i].status};
        memcpy(info.label,addons[i].label,sizeof(addons[i].label));
        memcpy((AddOnInfo *)list+written++,&info,sizeof(info)); /* Never touch unused list slots. */
    }
    if (hits) *hits=fill ? written : total;
    ++lists;
    printf("Runtime: AppContent add-on list, service %u, capacity %u: %u of %u\n",service,capacity,written,total);
    return 0;
}
/* Temporary data lives in /temp0 (runtime_file.c maps it to the user directory). */
static ABI int32_t temp_mount(uint32_t option,char *mount_point) {
    (void)option;
    require_initialized();
    if (!mount_point) return PARAMETER;
    memcpy(mount_point,"/temp0",7);
    puts("Runtime: AppContent temporary data mounted at /temp0");
    return 0;
}
static ABI int32_t temp_space(const char *mount_point,uint64_t *kb) {
    require_initialized();
    if (!mount_point || !kb) return PARAMETER;
    *kb=1024*1024; return 0; /* 1 GiB free */
}
/* An installed add-on's folder, read-only, as /addcontN: the game adds it to its search paths. */
static ABI int32_t addon_mount(uint32_t service,const void *label,char *mount_point) {
    require_initialized();
    if (!label) return PARAMETER;
    const AddOn *a=find_addon(service,label);
    if (!a || a->status!=INSTALLED) {
        printf("Runtime: AppContent mount of add-on %.16s (service %u): not found\n",(const char *)label,service);
        return NOT_FOUND;
    }
    if (!mount_point) return PARAMETER;
    char point[16]; /* SceAppContentMountPoint */
    snprintf(point,sizeof(point),"/addcont%u",(unsigned)(a-addons));
    if (runtime_file_mount(point,a->path)) {
        printf("Runtime: AppContent mount of add-on %s failed: too many mounts\n",a->label);
        return MOUNT_FULL;
    }
    memcpy(mount_point,point,strlen(point)+1);
    printf("Runtime: AppContent add-on %s mounted at %s (%s)\n",a->label,point,a->path);
    return 0;
}
static ABI int32_t entitlement_key(uint32_t service,const void *label,void *key) {
    require_initialized();
    if (!label || !key) return PARAMETER;
    const AddOn *a=find_addon(service,label);
    printf("Runtime: AppContent entitlement key of %.16s (service %u): %s\n",(const char *)label,service,
           a ? "given" : "no entitlement");
    if (!a) return NO_ENTITLEMENT;
    memcpy(key,a->key,sizeof(a->key)); /* all zero when the game's data name none */
    return 0;
}
uintptr_t runtime_content_resolve(const char *name) {
    if (!strcmp(name,"buYbeLOGWmA#libSceAppContent")) return (uintptr_t)temp_mount;
    if (!strcmp(name,"SaKib2Ug0yI#libSceAppContent")) return (uintptr_t)temp_space;
    if (!strcmp(name,"VANhIWcqYak#libSceAppContent")) return (uintptr_t)addon_mount;
    if (!strcmp(name,"XTWR0UXvcgs#libSceAppContent")) return (uintptr_t)entitlement_key;
    if (!strcmp(name,"g8cM39EUZ6o#libSceSysmodule")) return (uintptr_t)module_load;
    if (!strcmp(name,"fMP5NHUOaMk#libSceSysmodule")) return (uintptr_t)module_loaded;
    if (!strcmp(name,"eR2bZFAAU0Q#libSceSysmodule")) return (uintptr_t)module_unload;
    if (!strcmp(name,"R9lA82OraNs#libSceAppContent")) return (uintptr_t)content_init;
    if (!strcmp(name,"99b82IKXpH4#libSceAppContent")) return (uintptr_t)param_int;
    if (!strcmp(name,"xnd8BJzAxmk#libSceAppContent")) return (uintptr_t)addon_list;
    return 0;
}
void runtime_content_report(void) {
    printf("Runtime: AppContent references=%u, initialized=%u, parameter queries=%u, list queries=%u\n",refs,initialized,queries,lists);
}
