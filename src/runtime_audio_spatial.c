/* OWL, Sound output "7.1 surround" on a device Windows mixes in stereo (headphones): with spatial
 * sound on (Windows Sonic, Dolby Atmos for Headphones, DTS Headphone:X) Windows still reports two
 * channels, so a 7.1 WASAPI stream would be folded down before the spatial renderer sees it. A
 * spatial audio stream with a 7.1 bed of static objects reaches the renderer. One stream for all
 * ports: each port queues its frames in an SDL stream bound to no device, and this thread mixes
 * them into the eight objects. */
#ifdef _WIN32
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <spatialaudioclient.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#endif
#include "runtime_audio_spatial.h"

#ifdef _WIN32
#define FEEDS 25
#define BED 8
#define CHUNK 1024

static pthread_mutex_t control = PTHREAD_MUTEX_INITIALIZER; /* start and stop */
static pthread_mutex_t feed_lock = PTHREAD_MUTEX_INITIALIZER;
static SDL_AudioStream *feeds[FEEDS];
static int feed_count;
static HANDLE thread, stop_event, ready_event;
static atomic_int alive;
static char error_text[192];

static void fail(const char *what, HRESULT hr) {
    snprintf(error_text, sizeof(error_text), "%s (0x%08lx)", what, (unsigned long)hr);
}

static void mix_into(float *const out[BED], UINT32 frames) {
    static float mix[CHUNK * BED], part[CHUNK * BED]; /* one render thread at a time */
    for (UINT32 done = 0, n; done < frames; done += n) {
        n = frames - done < CHUNK ? frames - done : CHUNK;
        memset(mix, 0, n * BED * sizeof(float));
        pthread_mutex_lock(&feed_lock);
        for (int f = 0; f < FEEDS; ++f) {
            if (!feeds[f]) continue;
            int got = SDL_GetAudioStreamData(feeds[f], part, (int)(n * BED * sizeof(float)));
            for (int s = 0; s < got / (int)sizeof(float); ++s) mix[s] += part[s];
        }
        pthread_mutex_unlock(&feed_lock);
        for (UINT32 j = 0; j < n; ++j) for (int c = 0; c < BED; ++c) {
            float v = mix[j * BED + (UINT32)c];
            out[c][done + j] = v < -1.0f ? -1.0f : v > 1.0f ? 1.0f : v;
        }
    }
}

static int default_device_changed(IMMDeviceEnumerator *enumerator, const WCHAR *id) {
    IMMDevice *device = NULL;
    WCHAR *now = NULL;
    int changed = 1;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device))) {
        if (SUCCEEDED(IMMDevice_GetId(device, &now))) changed = wcscmp(now, id) != 0;
        CoTaskMemFree(now);
        IMMDevice_Release(device);
    }
    return changed;
}

static DWORD WINAPI render(void *unused) {
    (void)unused;
    /* SDL's 7.1 order: FL FR FC LFE BL BR SL SR. */
    static const AudioObjectType type[BED] = {
        AudioObjectType_FrontLeft, AudioObjectType_FrontRight, AudioObjectType_FrontCenter,
        AudioObjectType_LowFrequency, AudioObjectType_BackLeft, AudioObjectType_BackRight,
        AudioObjectType_SideLeft, AudioObjectType_SideRight};
    IMMDeviceEnumerator *enumerator = NULL;
    IMMDevice *device = NULL;
    ISpatialAudioClient *client = NULL;
    ISpatialAudioObjectRenderStream *stream = NULL;
    ISpatialAudioObject *object[BED] = {0};
    WCHAR *device_id = NULL;
    HANDLE event = CreateEventW(NULL, FALSE, FALSE, NULL);
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    const int com = SUCCEEDED(hr);
    WAVEFORMATEX format = {WAVE_FORMAT_IEEE_FLOAT, 1, 48000, 48000 * 4, 4, 32, 0};
    UINT32 dynamic = 0;
#define STEP(call, what) do { hr = (call); if (FAILED(hr)) { fail(what, hr); goto done; } } while (0)
    STEP(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator,
                          (void **)&enumerator), "no device enumerator");
    STEP(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device), "no playback device");
    STEP(IMMDevice_GetId(device, &device_id), "no device id");
    STEP(IMMDevice_Activate(device, &IID_ISpatialAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&client),
         "the device has no spatial audio interface");
    STEP(ISpatialAudioClient_GetMaxDynamicObjectCount(client, &dynamic), "spatial sound query failed");
    if (!dynamic) { /* 0 while no spatial format is turned on */
        snprintf(error_text, sizeof(error_text), "spatial sound is off for this device in Windows' sound settings");
        goto done;
    }
    STEP(ISpatialAudioClient_IsAudioObjectFormatSupported(client, &format), "float 48 kHz objects refused");
    {
        SpatialAudioObjectRenderStreamActivationParams params = {0};
        params.ObjectFormat = &format;
        params.StaticObjectTypeMask = AudioObjectType_FrontLeft | AudioObjectType_FrontRight |
            AudioObjectType_FrontCenter | AudioObjectType_LowFrequency | AudioObjectType_BackLeft |
            AudioObjectType_BackRight | AudioObjectType_SideLeft | AudioObjectType_SideRight;
        params.Category = AudioCategory_GameEffects;
        params.EventHandle = event;
        PROPVARIANT activation;
        PropVariantInit(&activation);
        activation.vt = VT_BLOB;
        activation.blob.cbSize = sizeof(params);
        activation.blob.pBlobData = (BYTE *)&params;
        STEP(ISpatialAudioClient_ActivateSpatialAudioStream(client, &activation,
                 &IID_ISpatialAudioObjectRenderStream, (void **)&stream), "7.1 spatial stream refused");
    }
    STEP(ISpatialAudioObjectRenderStream_Start(stream), "spatial stream did not start");
#undef STEP
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    atomic_store(&alive, 1);
    SetEvent(ready_event);
    printf("Runtime: spatial sound 7.1 stream started (%u dynamic objects offered by the spatial format)\n",
           (unsigned)dynamic);
    {
        HANDLE waits[2] = {stop_event, event};
        int quiet = 0;
        ULONGLONG checked = GetTickCount64();
        const char *lost = NULL;
        while (!lost) {
            DWORD woke = WaitForMultipleObjects(2, waits, FALSE, 200);
            if (woke == WAIT_OBJECT_0) break;
            if (woke != WAIT_OBJECT_0 + 1) {
                if (++quiet >= 10) lost = "no buffers asked for in 2 s";
            } else {
                quiet = 0;
                UINT32 free_objects = 0, frames = 0;
                hr = ISpatialAudioObjectRenderStream_BeginUpdatingAudioObjects(stream, &free_objects, &frames);
                if (FAILED(hr)) {
                    lost = "update refused";
                } else {
                    float *out[BED];
                    for (int c = 0; c < BED && !lost; ++c) {
                        BYTE *bytes = NULL;
                        UINT32 size = 0;
                        if (!object[c]) hr = ISpatialAudioObjectRenderStream_ActivateSpatialAudioObject(stream, type[c], &object[c]);
                        if (SUCCEEDED(hr)) hr = ISpatialAudioObject_GetBuffer(object[c], &bytes, &size);
                        if (FAILED(hr) || size < frames * sizeof(float)) lost = "channel buffer refused";
                        out[c] = (float *)bytes;
                    }
                    if (!lost) mix_into(out, frames);
                    hr = ISpatialAudioObjectRenderStream_EndUpdatingAudioObjects(stream);
                    if (FAILED(hr) && !lost) lost = "update failed";
                }
            }
            if (!lost && GetTickCount64() - checked >= 1000) {
                checked = GetTickCount64();
                hr = S_OK;
                if (default_device_changed(enumerator, device_id)) lost = "the default device changed";
            }
        }
        if (lost) printf("Runtime: spatial sound stream stopped: %s (0x%08lx)\n", lost, (unsigned long)hr);
    }
    ISpatialAudioObjectRenderStream_Stop(stream);
done:
    atomic_store(&alive, 0);
    for (int c = 0; c < BED; ++c) if (object[c]) ISpatialAudioObject_Release(object[c]);
    if (stream) ISpatialAudioObjectRenderStream_Release(stream);
    if (client) ISpatialAudioClient_Release(client);
    if (device) IMMDevice_Release(device);
    if (enumerator) IMMDeviceEnumerator_Release(enumerator);
    CoTaskMemFree(device_id);
    if (com) CoUninitialize();
    CloseHandle(event);
    return 0;
}

/* With `control` held. */
static void stop_thread(void) {
    SetEvent(stop_event);
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    CloseHandle(stop_event);
    CloseHandle(ready_event);
    thread = NULL;
}

/* With `control` held. */
static int start_thread(void) {
    error_text[0] = 0;
    stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ready_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    thread = CreateThread(NULL, 0, render, NULL, 0, NULL);
    if (!thread) {
        fail("no render thread", HRESULT_FROM_WIN32(GetLastError()));
        CloseHandle(stop_event);
        CloseHandle(ready_event);
        return 0;
    }
    HANDLE waits[2] = {ready_event, thread};
    if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0) return 1;
    stop_thread();
    return 0;
}

int audio_spatial_add(SDL_AudioStream *feed, const char **why) {
    pthread_mutex_lock(&control);
    if (thread && !atomic_load(&alive)) stop_thread(); /* a dead stream: start over */
    int ok = thread || start_thread();
    if (ok) {
        ok = 0;
        pthread_mutex_lock(&feed_lock);
        for (int f = 0; f < FEEDS && !ok; ++f) if (!feeds[f]) { feeds[f] = feed; ++feed_count; ok = 1; }
        pthread_mutex_unlock(&feed_lock);
    }
    *why = error_text;
    pthread_mutex_unlock(&control);
    return ok;
}

void audio_spatial_remove(SDL_AudioStream *feed) {
    pthread_mutex_lock(&control);
    pthread_mutex_lock(&feed_lock);
    for (int f = 0; f < FEEDS; ++f) if (feeds[f] == feed) { feeds[f] = NULL; --feed_count; }
    const int empty = !feed_count;
    pthread_mutex_unlock(&feed_lock);
    if (empty && thread) stop_thread();
    pthread_mutex_unlock(&control);
}

int audio_spatial_alive(void) { return atomic_load(&alive); }

#else

int audio_spatial_add(SDL_AudioStream *feed, const char **why) {
    (void)feed;
    *why = "spatial sound is Windows only";
    return 0;
}
void audio_spatial_remove(SDL_AudioStream *feed) { (void)feed; }
int audio_spatial_alive(void) { return 0; }

#endif
