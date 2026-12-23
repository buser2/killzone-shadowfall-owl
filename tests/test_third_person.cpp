// Experimental third person (src/thirdperson_hook.h): the model-view stubs run on a fake game
// object, the boom pose, the state gate (first-person play, aiming, free camera) and the settings.
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "../src/thirdperson_hook.h"

static std::vector<unsigned char> Bytes(const char* pattern) {
    int parsed[GOW3_SIGNATURE_MAX];
    const unsigned n = gow3_signature_parse(pattern, parsed);
    assert(n);
    std::vector<unsigned char> out(n);
    for (unsigned i = 0; i < n; ++i) out[i] = parsed[i] < 0 ? 0 : (unsigned char)parsed[i];
    return out;
}

static unsigned char* Executable(size_t size) {
#ifdef _WIN32
    void* p = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
#else
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) p = nullptr;
#endif
    assert(p);
    return static_cast<unsigned char*>(p);
}

static int answer;  // what the fake "first-person view?" query returns
static int queried;
__attribute__((sysv_abi)) static int Query(void*) {
    ++queried;
    return answer;
}

static float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

int main() {
    // Every site pattern starts its 16 replaced bytes at `at` and passes the shape check.
    for (const Gow3Signature& site : gow3_third_person_sites) {
        const std::vector<unsigned char> bytes = Bytes(site.pattern);
        assert(site.at + GOW3_THIRD_PERSON_LENGTH <= bytes.size());
        assert(gow3_third_person_site_ok(bytes.data() + site.at));
    }
    const unsigned char wrong[16] = {0x48, 0x8b, 0xbb, 0xd0, 0x01, 0, 0, 0x48, 0x8b, 0x07, 0xff, 0x90, 0xc0, 0, 0, 0};
    assert(!gow3_third_person_site_ok(wrong));

    // The stubs on a fake object: obj+0x1d0 -> inner, inner's vtable +0xc8 -> Query. A wrapper
    // stands in for the game function: push rbx; mov rbx,rdi; mov rax,rdi; jmp stub; the stub
    // comes back to pop rbx; ret, so al is what the game's next instruction would see.
    std::vector<void*> vtable(0xd0 / 8, nullptr);
    vtable[0xc8 / 8] = reinterpret_cast<void*>(&Query);
    void* inner[1] = {vtable.data()};
    alignas(16) unsigned char object[0x200] = {};
    void* inner_address = inner;
    std::memcpy(object + 0x1d0, &inner_address, 8);
    auto* cell = static_cast<Gow3ThirdPersonCell*>(std::calloc(1, sizeof(Gow3ThirdPersonCell)));
    unsigned char* code = Executable(4096);
    for (unsigned i = 0; i < GOW3_THIRD_PERSON_SITES; ++i) {
        unsigned char* wrapper = code + i * 256;
        unsigned char* stub = wrapper + 64;
        unsigned char* resume = wrapper + 32;
        const unsigned char head[] = {0x53, 0x48, 0x89, 0xfb, 0x48, 0x89, 0xf8, 0xe9};
        std::memcpy(wrapper, head, sizeof(head));
        const int32_t to_stub = (int32_t)(stub - (wrapper + sizeof(head) + 4));
        std::memcpy(wrapper + sizeof(head), &to_stub, 4);
        resume[0] = 0x5b;
        resume[1] = 0xc3;
        const std::vector<unsigned char> bytes = Bytes(gow3_third_person_sites[i].pattern);
        assert(gow3_third_person_build_stub(stub, (uintptr_t)stub, bytes.data() + gow3_third_person_sites[i].at, cell,
                                            (uintptr_t)resume, (int)i) == 58);
        assert(!gow3_third_person_build_stub(stub + 128, 0x10000000, bytes.data() + gow3_third_person_sites[i].at, cell,
                                             0x10000000ull + 0x100000000ull, (int)i));
        assert(!gow3_third_person_build_stub(stub + 128, (uintptr_t)stub, bytes.data() + gow3_third_person_sites[i].at, cell,
                                             (uintptr_t)resume, GOW3_THIRD_PERSON_SITES));
        using Fn = __attribute__((sysv_abi)) uint8_t (*)(void*);
        Fn run = reinterpret_cast<Fn>(wrapper);
        const uint32_t before = cell->first_person;
        cell->force = 0;
        answer = 0;
        assert(run(object) == 0 && cell->first_person == before + 1);  // first-person play, counted
        answer = 1;
        assert(run(object) == 1 && cell->first_person == before + 1);  // the game's own detached view
        cell->force = 1;
        answer = 0;
        assert(run(object) == 1 && cell->first_person == before + 2);  // forced "detached", still counted
        answer = 1;
        assert(run(object) == 1 && cell->first_person == before + 2);
        assert(cell->calls[i] == 4 && cell->plays[i] == 2);  // per site: every call, the false answers
    }
    assert(queried == 12);  // the game's query always runs

    // The visit trampoline: mov rdx,r14; movabs rax,visit; jmp rax.
    unsigned char trampoline[GOW3_THIRD_PERSON_TRAMPOLINE];
    const uintptr_t visit = 0x123456789abcdef0ull;
    assert(gow3_third_person_build_trampoline(trampoline, visit) == GOW3_THIRD_PERSON_TRAMPOLINE);
    uintptr_t target;
    std::memcpy(&target, trampoline + 5, 8);
    assert(trampoline[0] == 0x4c && trampoline[1] == 0x89 && trampoline[2] == 0xf2 && target == visit &&
           trampoline[13] == 0xff && trampoline[14] == 0xe0);

    // The zoom: [camera+0x1d0] (1 from the hip, 0.2 at full zoom).
    alignas(16) unsigned char camera[0x200] = {};
    float zoom = 0.7f;
    std::memcpy(camera + 0x1d0, &zoom, 4);
    assert(std::fabs(gow3_third_person_zoom((uintptr_t)camera) - 0.7f) < 1e-6f);
    zoom = NAN;
    std::memcpy(camera + 0x1d0, &zoom, 4);
    assert(gow3_third_person_zoom((uintptr_t)camera) == 1.f);
    assert(gow3_third_person_zoom(0) == 1.f);

    // The boom: facing +X (right -Y, up +Z), eye at (10,20,1.7).
    const float native[16] = {0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 10, 20, 1.7f, 1};
    Gow3ThirdPersonSettings s = {1, 1.8f, 0.15f, 0.45f, 20.0f, nullptr, 0, 0};
    float m[16];
    std::memcpy(m, native, sizeof(m));
    assert(gow3_third_person_pose(m, &s, 1.0f) && gow3_free_camera_valid(m));
    assert(std::fabs(m[12] - 8.2f) < 1e-4f && std::fabs(m[13] - 19.55f) < 1e-4f && std::fabs(m[14] - 1.85f) < 1e-4f);
    {   // The screen centre passes through the aim point 20 m ahead of the eye.
        const float to[3] = {30 - m[12], 20 - m[13], 1.7f - m[14]};
        const float len = std::sqrt(Dot(to, to));
        assert(Dot(m + 4, to) / len > 0.99999f);
        assert(m[10] > 0.99f);  // still upright
    }
    std::memcpy(m, native, sizeof(m));
    assert(gow3_third_person_pose(m, &s, 0.5f) && std::fabs(m[12] - 9.1f) < 1e-4f);
    {   // Looking 80 degrees up: the boom's drop below the eye stays within 0.6 m (+ height).
        const float c = std::cos(1.396f), sn = std::sin(1.396f);
        const float up[16] = {0, -1, 0, 0, c, 0, sn, 0, -sn, 0, c, 0, 10, 20, 1.7f, 1};
        std::memcpy(m, up, sizeof(m));
        assert(gow3_third_person_pose(m, &s, 1.0f) && m[14] >= 1.7f - 0.6f + 0.15f - 1e-4f);
    }
    float broken[16];
    std::memcpy(broken, native, sizeof(broken));
    broken[4] = 2;
    assert(!gow3_third_person_pose(broken, &s, 1.0f) && broken[4] == 2);  // left untouched
    std::memcpy(m, native, sizeof(m));
    assert(!gow3_third_person_pose(m, &s, 0.0f) && !std::memcmp(m, native, sizeof(m)));

    // The gate: on only while the game is in first-person play (the count moves) and not aiming.
    Gow3ThirdPersonState st = {};
    st.reason = -1;
    uint32_t count = 0;
    const uintptr_t view = 0x1000;
    int force = 0;
    for (int i = 0; i < 10; ++i) {
        std::memcpy(m, native, sizeof(m));
        force = gow3_third_person_step(&st, &s, 1, view, m, 1.0f, ++count, 0, 1 / 60.f);
    }
    assert(force && st.weight > 0.8f && st.reason == GOW3_TP_ON && m[12] < 9.0f);
    for (int i = 0; i < 30; ++i) {  // aiming: back to the sights in ~0.2 s, arms shown again
        std::memcpy(m, native, sizeof(m));
        force = gow3_third_person_step(&st, &s, 1, view, m, 0.7f, ++count, 0, 1 / 60.f);
    }
    assert(!force && st.weight == 0 && st.reason == GOW3_TP_AIMING && !std::memcmp(m, native, sizeof(m)));
    for (int i = 0; i < 30; ++i) {  // zoom 0.96: still aiming (hysteresis), 1.0: out again
        std::memcpy(m, native, sizeof(m));
        gow3_third_person_step(&st, &s, 1, view, m, i < 10 ? 0.96f : 1.0f, ++count, 0, 1 / 60.f);
        if (i < 10) assert(st.ads);
    }
    assert(!st.ads && st.weight == 1.f);
    for (int i = 0; i < 25; ++i) {  // the game stops answering "first person" (a cutscene): cut
        std::memcpy(m, native, sizeof(m));
        force = gow3_third_person_step(&st, &s, 1, view, m, 1.0f, count, 0, 1 / 60.f);
    }
    assert(!force && st.weight == 0 && st.reason == GOW3_TP_NOT_FIRST_PERSON && !std::memcmp(m, native, sizeof(m)));
    for (int i = 0; i < 20; ++i) {
        std::memcpy(m, native, sizeof(m));
        gow3_third_person_step(&st, &s, 1, view, m, 1.0f, ++count, 0, 1 / 60.f);
    }
    assert(st.weight == 1.f);
    std::memcpy(m, native, sizeof(m));
    force = gow3_third_person_step(&st, &s, 1, view, m, 1.0f, ++count, 1, 1 / 60.f);  // free camera
    assert(!force && st.weight == 0 && !std::memcmp(m, native, sizeof(m)));
    for (int i = 0; i < 20; ++i) gow3_third_person_step(&st, &s, 1, view, m, 1.0f, ++count, 0, 1 / 60.f);
    std::memcpy(m, native, sizeof(m));
    gow3_third_person_step(&st, &s, 1, view + 8, m, 1.0f, ++count, 0, 1 / 60.f);  // another view: from 0
    assert(st.weight < 0.1f);
    for (int i = 0; i < 40; ++i) {  // switched off: blends back to first person
        std::memcpy(m, native, sizeof(m));
        force = gow3_third_person_step(&st, &s, 0, view + 8, m, 1.0f, ++count, 0, 1 / 60.f);
    }
    assert(!force && st.weight == 0 && st.reason == GOW3_TP_SWITCHED_OFF);

    // Settings: nothing without the variables; clamps; the switch file.
#ifdef _WIN32
    _putenv("GOW3_THIRD_PERSON=");
    _putenv("GOW3_THIRD_PERSON_FILE=");
#else
    unsetenv("GOW3_THIRD_PERSON");
    unsetenv("GOW3_THIRD_PERSON_FILE");
#endif
    Gow3ThirdPersonSettings read = {};
    assert(!gow3_third_person_settings(&read) && !read.wanted);
    assert(read.distance == 1.8f && read.height == 0.15f && read.side == 0.45f && read.converge == 20.0f);
#ifdef _WIN32
    _putenv("GOW3_THIRD_PERSON=0");
    assert(!gow3_third_person_settings(&read));
    _putenv("GOW3_THIRD_PERSON=1");
    _putenv("GOW3_THIRD_PERSON_DISTANCE=99");
    _putenv("GOW3_THIRD_PERSON_SIDE=-0.5");
#else
    setenv("GOW3_THIRD_PERSON", "0", 1);
    assert(!gow3_third_person_settings(&read));
    setenv("GOW3_THIRD_PERSON", "1", 1);
    setenv("GOW3_THIRD_PERSON_DISTANCE", "99", 1);
    setenv("GOW3_THIRD_PERSON_SIDE", "-0.5", 1);
#endif
    assert(gow3_third_person_settings(&read) && read.wanted && read.distance == 4.0f && read.side == -0.5f);
    const char* path = "third-person-switch-test.txt";
    FILE* f = std::fopen(path, "wb");
    std::fputs("0\n", f);
    std::fclose(f);
    read.file = path;
    Gow3ThirdPersonState poll = {};
    gow3_third_person_poll(&poll, &read, 0.f);
    assert(!read.wanted);
    f = std::fopen(path, "wb");
    std::fputs("1", f);
    std::fclose(f);
    gow3_third_person_poll(&poll, &read, 0.1f);
    assert(!read.wanted);  // read 4 times a second only
    gow3_third_person_poll(&poll, &read, 0.2f);
    assert(read.wanted);
    std::remove(path);

    std::puts("PASS: third person (model-view stubs, trampoline, zoom, boom, gate, settings)");
    return 0;
}
