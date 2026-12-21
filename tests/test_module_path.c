/* sceKernelLoadStartModule / sceKernelDlsym must survive a guest pointer that is not readable
 * (a failed call's -1 used as a string): one diagnostic line and EFAULT instead of a fault in
 * printf. Links runtime_module.c alone. */
#include "runtime.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
uintptr_t runtime_image_start, runtime_image_end;
uintptr_t runtime_lookup(const RuntimeExport *table,size_t count,const char *nid) {
    for (size_t i=0;i<count;++i) if (!strcmp(table[i].name,nid)) return (uintptr_t)table[i].function;
    return 0;
}
typedef int32_t (ABI *LoadStart)(const char *,uint64_t,const void *,uint32_t,const void *,int32_t *);
typedef int32_t (ABI *Dlsym)(int32_t,const char *,void **);
#define EFAULT_RESULT ((int32_t)0x8002000e)
int main(void) {
    static unsigned char image[4096];
    runtime_image_start=(uintptr_t)image;
    RuntimeDynamicExport exports[1]={{"AAAAAAAAAAA",0x10}};
    RuntimeDynamicModule module={.path="/app0/test.prx",.base=0,.size=64,.export_count=1,.exports=exports};
    runtime_module_register(&module,image);
    LoadStart load=(LoadStart)runtime_module_resolve("sceKernelLoadStartModule");
    Dlsym dlsym_=(Dlsym)runtime_module_resolve("sceKernelDlsym");
    assert(load && dlsym_);
    int32_t result=-1;
    /* the case from the OWL 1.2.0 report: a path pointer of -1 */
    assert(load((const char *)(uintptr_t)-1,0,NULL,0,NULL,&result)==EFAULT_RESULT);
    assert(load(NULL,0,NULL,0,NULL,&result)==EFAULT_RESULT);
    assert(dlsym_(0x100,(const char *)(uintptr_t)-1,(void **)&result)==EFAULT_RESULT);
#ifdef _WIN32
    /* reserved but uncommitted page, and a string that runs into one */
    char *pages=VirtualAlloc(NULL,2*4096,MEM_RESERVE,PAGE_NOACCESS);
    assert(pages && VirtualAlloc(pages,4096,MEM_COMMIT,PAGE_READWRITE));
    assert(load(pages+4096,0,NULL,0,NULL,&result)==EFAULT_RESULT);
    memset(pages+4096-4,'x',4); /* no terminator before the unreadable page */
    assert(load(pages+4096-4,0,NULL,0,NULL,&result)==EFAULT_RESULT);
    memcpy(pages+4096-4,"x\0",2); /* terminated just before it: readable, simply not linked */
    assert(load(pages+4096-4,0,NULL,0,NULL,&result)==(int32_t)0x80020002);
    VirtualFree(pages,0,MEM_RELEASE);
#endif
    /* normal behavior is unchanged */
    assert(load("/app0/test.prx",0,NULL,0,NULL,&result)==0x100 && result==0);
    assert(load("test.prx",0,NULL,0,NULL,&result)==0x100);
    assert(load("/app0/other.prx",0,NULL,0,NULL,&result)==(int32_t)0x80020002);
    void *address=NULL;
    assert(dlsym_(0x100,"AAAAAAAAAAA",&address)==0 && address==image+0x10);
    assert(dlsym_(0x100,NULL,&address)==(int32_t)0x80020016);
    puts("module path test OK");
    return 0;
}
