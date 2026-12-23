/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL: a stand-in libxess.dll for tests/test_xess_loader.cpp. No Intel code: it only exports the
 * names the loader resolves. FAKE_XESS_full: every entry point, version 2.0.2. FAKE_XESS_novk: no
 * xessVK* functions (like a DirectX-only XeSS 1.x build). FAKE_XESS_old: version 1.2.0. */
#include <stdint.h>

#define EXPORT __declspec(dllexport)

typedef struct { uint16_t major, minor, patch, reserved; } version_t;

EXPORT int xessGetVersion(version_t* v) {
#ifdef FAKE_XESS_old
    v->major = 1; v->minor = 2; v->patch = 0;
#else
    v->major = 2; v->minor = 0; v->patch = 2;
#endif
    v->reserved = 0;
    return 0;
}
EXPORT int xessDestroyContext(void* c) { (void)c; return 0; }
EXPORT int xessGetOptimalInputResolution(void* c, const void* o, int q, void* a, void* b, void* d) {
    (void)c; (void)o; (void)q; (void)a; (void)b; (void)d; return 0;
}
EXPORT int xessSetJitterScale(void* c, float x, float y) { (void)c; (void)x; (void)y; return 0; }
EXPORT int xessSetVelocityScale(void* c, float x, float y) { (void)c; (void)x; (void)y; return 0; }
EXPORT int xessSetLoggingCallback(void* c, int l, void* f) { (void)c; (void)l; (void)f; return 0; }
EXPORT int xessIsOptimalDriver(void* c) { (void)c; return 0; }
#ifndef FAKE_XESS_novk
EXPORT int xessVKGetRequiredInstanceExtensions(uint32_t* n, const char* const** e, uint32_t* v) {
    *n = 0; *e = 0; *v = (1u << 22) | (3u << 12); return 0;
}
EXPORT int xessVKGetRequiredDeviceExtensions(void* i, void* p, uint32_t* n, const char* const** e) {
    (void)i; (void)p; *n = 0; *e = 0; return 0;
}
EXPORT int xessVKGetRequiredDeviceFeatures(void* i, void* p, void** f) { (void)i; (void)p; *f = 0; return 0; }
EXPORT int xessVKCreateContext(void* i, void* p, void* d, void** c) {
    (void)i; (void)p; (void)d; *c = 0; return -1; /* unsupported device: no GPU work in tests */
}
EXPORT int xessVKInit(void* c, const void* p) { (void)c; (void)p; return -3; }
EXPORT int xessVKExecute(void* c, void* b, const void* p) { (void)c; (void)b; (void)p; return -3; }
#endif
