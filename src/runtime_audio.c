/* libSceAudioOut on SDL3 audio streams. sceAudioOutOutput returns once per
 * buffer period on a steady clock, like PS4 hardware: FMOD's output thread
 * reads 256-frame slots out of its mixer's 512-frame ring, and returning in
 * bursts (whenever the device pulls a quantum) lets it overtake the mixer and
 * play stale halves - a click every 10.7 ms. The lowest SDL queue level of
 * each window is steered to two buffers (silence prefill on underrun, ±3%
 * cadence corrections), which also absorbs device clock drift. Without an audio device (headless runs, GOW3_AUDIO=none)
 * ports only follow the clock. The Sound output setting picks what the 7.1 ports become: the device
 * as it is, a stereo fold, or a 7.1 bed for Windows spatial sound (runtime_audio_spatial.c). */
#define _GNU_SOURCE
#include "runtime.h"
#include "gpu/gow3gpu.h"
#include "runtime_audio_spatial.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <SDL3/SDL.h>

#define PORTS 25
#define ERR_NOT_OPENED ((int32_t)0x80260001)
#define ERR_INVALID_PORT ((int32_t)0x80260003)
#define ERR_INVALID_POINTER ((int32_t)0x80260004)
#define ERR_PORT_FULL ((int32_t)0x80260005)
#define ERR_INVALID_SIZE ((int32_t)0x80260006)
#define ERR_INVALID_FORMAT ((int32_t)0x80260007)
#define ERR_INVALID_FREQ ((int32_t)0x80260008)
#define ERR_INVALID_VOLUME ((int32_t)0x80260009)
#define ERR_INVALID_TYPE ((int32_t)0x8026000A)
#define ERR_ALREADY_INIT ((int32_t)0x8026000E)
#define ERR_NOT_INIT ((int32_t)0x8026000F)
#define VOLUME_0DB 32768
enum { SOUND_AUTO, SOUND_STEREO, SOUND_SURROUND }; /* gow3gpu_sound_output() */

typedef struct {
    int used, type, channels, is_float, frames, sample_bytes, std_layout, downmix;
    int32_t volume[8];
    float extra_gain; /* pad speaker volume (launcher) */
    SDL_AudioStream *stream; /* to the device, or (spatial) the queue the spatial stream reads */
    int sound_mode, spatial, spatial_losses, speakers, reported_channels; /* 7.1 ports: Sound output */
    uint64_t spatial_since_ns;
    uint64_t next_deadline_ns; /* next return of sceAudioOutOutput */
    int64_t adjust_ns; int window_min, window_count; /* queue level control */
    uint64_t last_output_us;
    pthread_mutex_t lock;
    FILE *dump;                     /* GOW3_AUDIO_DUMP: raw converted PCM per port */
    int stats;
    uint64_t stat_start_ns, stat_last_ns, stat_max_gap_ns; /* GOW3_AUDIO_STATS */
    unsigned stat_starved, stat_buffers; int stat_min_queued;
} Port;
typedef struct { uint16_t output; uint8_t channel, reserved; int16_t volume; uint16_t reroute; uint64_t flag, reserved64[2]; } PortState;
_Static_assert(sizeof(PortState)==32,"AudioOut port state layout");

static pthread_mutex_t table_lock=PTHREAD_MUTEX_INITIALIZER;
static Port ports[PORTS];
static int initialized, sdl_ready=-1;
static size_t buffers_out, ports_opened;

static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec; }
static void sleep_until(uint64_t deadline) {
#ifdef _WIN32
    /* winpthreads' clock_nanosleep only takes CLOCK_REALTIME (EINVAL otherwise). */
    for (uint64_t now=now_ns(); now<deadline; now=now_ns()) compat_sleep_ns(deadline-now);
#else
    struct timespec t={(time_t)(deadline/1000000000u),(long)(deadline%1000000000u)};
    while (clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&t,NULL)) {}
#endif
}
static int sdl_audio(void) {
    if (sdl_ready<0) {
        const char *mode=getenv("GOW3_AUDIO");
        sdl_ready = (!mode || strcmp(mode,"none")) && SDL_InitSubSystem(SDL_INIT_AUDIO);
        printf("Runtime: audio backend %s\n", sdl_ready ? SDL_GetCurrentAudioDriver() : "timer (silent)");
    }
    return sdl_ready;
}
static int port_range(int type, int *first, int *last) {
    switch (type) {
    case 0: *first=0; *last=7; return 1;      /* main */
    case 1: *first=8; *last=8; return 1;      /* bgm */
    case 2: *first=9; *last=12; return 1;     /* voice */
    case 3: *first=13; *last=16; return 1;    /* personal */
    case 4: *first=17; *last=20; return 1;    /* pad speaker */
    case 126: *first=21; *last=22; return 1;  /* audio3d */
    case 127: *first=23; *last=24; return 1;  /* aux */
    default: return 0;
    }
}
/* SDL's 7.1-to-stereo matrix keeps only ~0.21 of the front channels (-13.5 dB), so the game
   was far too quiet on stereo outputs. Folds SDL-ordered FL FR C LFE BL BR SL SR frames to
   stereo in place: fronts at full level, center and surrounds at -3 dB, LFE dropped, clamped.
   Returns the stereo byte count. */
static size_t downmix_stereo(unsigned char *buf, size_t frames, int is_float) {
    const float k=0.70710678f;
    for (size_t f=0;f<frames;++f) {
        float s[8], lr[2];
        for (int c=0;c<8;++c) {
            if (is_float) memcpy(&s[c],buf+(f*8+(size_t)c)*4,4);
            else { int16_t v; memcpy(&v,buf+(f*8+(size_t)c)*2,2); s[c]=(float)v/32768.0f; }
        }
        lr[0]=s[0]+k*(s[2]+s[4]+s[6]); lr[1]=s[1]+k*(s[2]+s[5]+s[7]);
        for (int c=0;c<2;++c) {
            float v=lr[c]<-1.0f ? -1.0f : lr[c]>1.0f ? 1.0f : lr[c];
            if (is_float) memcpy(buf+(f*2+(size_t)c)*4,&v,4);
            else { int16_t o=(int16_t)(v*32767.0f); memcpy(buf+(f*2+(size_t)c)*2,&o,2); }
        }
    }
    return frames*2*(is_float ? 4u : 2u);
}
static Port *port_of(int32_t handle, int32_t *error) {
    int id=handle & 0xff;
    if ((handle & 0x3f000000)!=0x20000000 || id>=PORTS) { *error=ERR_INVALID_PORT; return NULL; }
    if (!ports[id].used) { *error=ERR_NOT_OPENED; return NULL; }
    return &ports[id];
}

static ABI int32_t audio_init(void) {
    pthread_mutex_lock(&table_lock);
    int32_t r=initialized ? ERR_ALREADY_INIT : 0;
    initialized=1;
    pthread_mutex_unlock(&table_lock);
    return r;
}
/* Controller speaker sounds (port type 4) play on the main output; the controller speaker setting
 * (0..100, launcher Controls and in-game menu, live) scales them, 0 mutes them while the port
 * keeps its timing. */
static float pad_speaker_gain(void) {
    int percent=gow3gpu_pad_speaker_percent();
    percent=percent<0 ? 0 : percent>100 ? 100 : percent;
    return (float)percent/100.0f;
}
static int sound_mode(void) {
    int mode=gow3gpu_sound_output();
    return mode==SOUND_STEREO || mode==SOUND_SURROUND ? mode : SOUND_AUTO;
}
static int device_channels(void) {
    SDL_AudioSpec device; int device_frames;
    return SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&device,&device_frames) ? device.channels : 0;
}
static void open_device_stream(Port *p) {
    SDL_AudioSpec spec={p->is_float ? SDL_AUDIO_F32 : SDL_AUDIO_S16, p->downmix ? 2 : p->channels, 48000};
    p->stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,NULL,NULL);
}
#ifdef _WIN32
/* When WASAPI cannot open a stream (SpartanPort ad2784f) and the user did not force a driver,
 * the audio subsystem is restarted on DirectSound, if no other port has a stream open yet. */
static void try_audio_fallback(Port *p, int id) {
    const char *driver = SDL_GetCurrentAudioDriver();
    if (!driver || strcmp(driver, "wasapi") || getenv("SDL_AUDIO_DRIVER")) return;
    for (int i = 0; i < PORTS; ++i) {
        if (ports[i].used && ports[i].stream) return;
    }
    int has_ds = 0, n = SDL_GetNumAudioDrivers();
    for (int i = 0; i < n; ++i) {
        const char *d = SDL_GetAudioDriver(i);
        if (d && !strcmp(d, "directsound")) { has_ds = 1; break; }
    }
    if (!has_ds) return;
    fprintf(stderr, "Runtime: SDL audio stream failed on wasapi (%s); trying directsound for port %d\n", SDL_GetError(), id);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "directsound", SDL_HINT_OVERRIDE);
    sdl_ready = SDL_InitSubSystem(SDL_INIT_AUDIO);
    const char *new_driver = sdl_ready ? SDL_GetCurrentAudioDriver() : NULL;
    if (sdl_ready && new_driver && !strcmp(new_driver, "directsound")) {
        printf("Runtime: audio backend %s (fallback from wasapi)\n", new_driver);
        p->downmix = p->channels == 8 && (p->sound_mode == SOUND_STEREO || device_channels() == 2);
        open_device_stream(p);
    } else {
        fprintf(stderr, "Runtime: directsound audio backend failed (current: %s, error: %s) for port %d\n",
                new_driver ? new_driver : "none", SDL_GetError(), id);
    }
}
#endif
/* The 7.1 bed for a device Windows mixes in stereo: the port's frames go to a queue that
 * runtime_audio_spatial.c plays through Windows spatial sound. */
static int open_spatial(Port *p, int id) {
    const SDL_AudioSpec from={p->is_float ? SDL_AUDIO_F32 : SDL_AUDIO_S16,8,48000}, bed={SDL_AUDIO_F32,8,48000};
    const char *why="";
    if (p->spatial_losses>=3) why="the spatial stream kept stopping";
    else if ((p->stream=SDL_CreateAudioStream(&from,&bed))) {
        if (audio_spatial_add(p->stream,&why)) {
            p->spatial=1; p->downmix=0; p->speakers=8; p->spatial_since_ns=now_ns();
            return 1;
        }
        SDL_DestroyAudioStream(p->stream); p->stream=NULL;
    } else why=SDL_GetError();
    fprintf(stderr,"Runtime: 7.1 surround not available for port %d: %s; playing as Auto\n",id,why);
    return 0;
}
/* Opens the port's stream for p->sound_mode. Auto: a 7.1 port goes to the device as it is, folded
 * to stereo on a stereo device. Stereo: always folded. 7.1: a 5.1 or 7.1 device as in Auto; on a
 * device Windows mixes in stereo (headphones) the spatial sound bed, or as Auto without one. */
static void open_output(Port *p, int id) {
    p->stream=NULL; p->downmix=0; p->spatial=0; p->speakers=2;
    if (!sdl_audio()) return;
    const int device=device_channels();
    p->downmix=p->channels==8 && (p->sound_mode==SOUND_STEREO || device==2);
    if (p->channels==8 && p->sound_mode!=SOUND_STEREO && device>=6) p->speakers=device>=8 ? 8 : 6;
    if (!(p->channels==8 && p->sound_mode==SOUND_SURROUND && device<=2 && open_spatial(p,id))) {
        open_device_stream(p);
#ifdef _WIN32
        if (!p->stream) try_audio_fallback(p, id);
#endif
        if (p->stream) SDL_ResumeAudioStreamDevice(p->stream);
        else fprintf(stderr,"Runtime: SDL audio stream failed (%s); port %d uses the timer sink\n",SDL_GetError(),id);
    }
    if (p->channels==8 && p->stream) {
        static const char *const names[3]={"auto","stereo","7.1"};
        const char *name=SDL_GetAudioDeviceName(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
        printf("Runtime: audio port %d sound output %s, Windows device \"%s\" %d ch -> %s\n",id,names[p->sound_mode],
               name ? name : "?",device,
               p->spatial ? "7.1 through spatial sound" : p->downmix ? "stereo downmix" : "all 8 channels to Windows");
    }
}
static void close_output(Port *p) {
    if (p->spatial) audio_spatial_remove(p->stream);
    if (p->stream) SDL_DestroyAudioStream(p->stream);
    p->stream=NULL; p->spatial=0;
}
/* The setting changed in the menu, or the spatial stream died (another default device, spatial sound
 * turned off). With p->lock held. */
static void reopen_output(Port *p, int id, int mode) {
    const int was_downmix=p->downmix;
    /* Same setting: the spatial stream died. Only quick deaths count towards giving up. */
    p->spatial_losses=mode==p->sound_mode && now_ns()-p->spatial_since_ns<30000000000u ? p->spatial_losses+1 : 0;
    close_output(p);
    p->sound_mode=mode;
    open_output(p,id);
    p->window_count=0; p->adjust_ns=0;
    if (p->dump && p->downmix!=was_downmix) { fclose(p->dump); p->dump=NULL; } /* one layout per dump file */
}
static ABI int32_t audio_open(int32_t user, int32_t type, int32_t index, uint32_t length, uint32_t freq, uint32_t param) {
    (void)user; (void)index;
    if (!initialized) return ERR_NOT_INIT;
    if (!length || length>2048 || (length & 0xff)) return ERR_INVALID_SIZE;
    if (freq!=48000) return ERR_INVALID_FREQ;
    uint32_t format=param & 0xff;
    if (format>7) return ERR_INVALID_FORMAT;
    int first, last;
    if (!port_range(type,&first,&last)) return ERR_INVALID_TYPE;
    static const int channels[8]={1,2,8,1,2,8,8,8};
    pthread_mutex_lock(&table_lock);
    int id=-1;
    for (int i=first;i<=last;++i) if (!ports[i].used) { id=i; break; }
    if (id<0) { pthread_mutex_unlock(&table_lock); return ERR_PORT_FULL; }
    Port *p=&ports[id];
    memset(p,0,sizeof(*p));
    pthread_mutex_init(&p->lock,NULL);
    p->used=1; p->type=type; p->channels=channels[format]; p->is_float=format>=3 && format!=6;
    p->sample_bytes=p->is_float ? 4 : 2; p->frames=(int)length; p->std_layout=format>=6;
    for (int c=0;c<8;++c) p->volume[c]=VOLUME_0DB;
    p->extra_gain=type==4 ? pad_speaker_gain() : 1.0f;
    p->sound_mode=sound_mode();
    open_output(p,id);
    p->stats=getenv("GOW3_AUDIO_STATS")!=NULL;
    const char *dump=getenv("GOW3_AUDIO_DUMP");
    if (dump) {
        char path[4096];
        snprintf(path,sizeof(path),"%s.port%d.%dch.%s",dump,id,p->downmix ? 2 : p->channels,p->is_float ? "f32" : "s16");
        p->dump=fopen(path,"wb");
    }
    ++ports_opened;
    pthread_mutex_unlock(&table_lock);
    printf("Runtime: audio port %d opened (type %d, %d ch, %s, %u frames%s)\n",id,type,p->channels,p->is_float ? "float" : "s16",length,
           p->downmix ? ", downmixed to stereo" : p->spatial ? ", spatial 7.1" : "");
    return (type<<16) | id | 0x20000000;
}
static ABI int32_t audio_close(int32_t handle) {
    pthread_mutex_lock(&table_lock);
    int32_t error=0;
    Port *p=port_of(handle,&error);
    if (p) {
        pthread_mutex_lock(&p->lock);
        close_output(p);
        if (p->dump) fclose(p->dump);
        p->dump=NULL;
        p->used=0;
        pthread_mutex_unlock(&p->lock);
    }
    pthread_mutex_unlock(&table_lock);
    return p ? 0 : error;
}
/* `pace`: wait for this port's next period. sceAudioOutOutputs waits once for all its ports. */
static int32_t output_port(int32_t handle, const void *data, int pace) {
    int32_t error=0;
    pthread_mutex_lock(&table_lock);
    Port *p=port_of(handle,&error);
    pthread_mutex_unlock(&table_lock);
    if (!p) return error;
    pthread_mutex_lock(&p->lock);
    if (data && p->channels==8) {
        const int mode=sound_mode();
        if (mode!=p->sound_mode || (p->spatial && !audio_spatial_alive())) reopen_output(p,(int)(p-ports),mode);
    }
    size_t samples=(size_t)p->frames*(size_t)p->channels, bytes=samples*(size_t)p->sample_bytes;
    uint64_t period=(uint64_t)p->frames*1000000000u/48000u;
    if (data) {
        /* Apply per-channel volume and map PS4 8ch (L R C LFE SL SR BL BR) to SDL 7.1 order. */
        unsigned char converted[2048*8*4];
        static const int remap[8]={0,1,2,3,6,7,4,5};
        if (p->type==4) p->extra_gain=pad_speaker_gain(); /* live: launcher or in-game menu */
        for (size_t f=0;f<(size_t)p->frames;++f) for (int c=0;c<p->channels;++c) {
            int target=p->channels==8 && !p->std_layout ? remap[c] : c;
            size_t from=f*(size_t)p->channels+(size_t)c, to=f*(size_t)p->channels+(size_t)target;
            float gain=(float)p->volume[c]/VOLUME_0DB*p->extra_gain;
            if (p->is_float) { float v; memcpy(&v,(const char *)data+from*4,4); v*=gain; memcpy(converted+to*4,&v,4); }
            else { int16_t v; memcpy(&v,(const char *)data+from*2,2); v=(int16_t)((float)v*gain); memcpy(converted+to*2,&v,2); }
        }
        if (p->downmix) bytes=downmix_stereo(converted,(size_t)p->frames,p->is_float);
        if (p->dump) fwrite(converted,1,bytes,p->dump);
        if (p->stats) {
            uint64_t now=now_ns();
            if (!p->stat_start_ns) { p->stat_start_ns=now; p->stat_min_queued=1<<30; }
            else if (now-p->stat_last_ns>p->stat_max_gap_ns) p->stat_max_gap_ns=now-p->stat_last_ns;
            p->stat_last_ns=now; ++p->stat_buffers;
            if (p->stream) {
                int queued=SDL_GetAudioStreamQueued(p->stream);
                if (queued<p->stat_min_queued) p->stat_min_queued=queued;
                if (queued==0) ++p->stat_starved;
            }
            if (now-p->stat_start_ns>=5000000000u) {
                printf("Audio stats port %d: %u buffers/5s (expected %u), max gap %.2f ms, min queued %d bytes, starved %u\n",
                       (int)(p-ports),p->stat_buffers,(unsigned)(5u*48000u/(unsigned)p->frames),p->stat_max_gap_ns/1e6,
                       p->stat_min_queued,p->stat_starved);
                p->stat_start_ns=now; p->stat_max_gap_ns=0; p->stat_starved=0; p->stat_buffers=0; p->stat_min_queued=1<<30;
            }
        }
        if (pace) {
            uint64_t now=now_ns();
            if (!p->next_deadline_ns || now>p->next_deadline_ns+8*period) p->next_deadline_ns=now; /* start or stall: restart cadence */
            else sleep_until(p->next_deadline_ns);
            p->next_deadline_ns+=period;
        }
        if (p->stream) {
            /* The device drains the queue in quanta (21 ms on PipeWire), so the level
               is a sawtooth: its minimum over ~32 buffers is what gets controlled. */
            int low=2*(int)bytes, queued=SDL_GetAudioStreamQueued(p->stream);
            if (queued<(int)bytes) {
                static const unsigned char silence[2048*8*4];
                SDL_PutAudioStreamData(p->stream,silence,low-queued<(int)bytes ? low-queued : (int)bytes);
                queued=low;
            }
            if (!p->window_count || queued<p->window_min) p->window_min=queued;
            if (++p->window_count==32) {
                p->adjust_ns=p->window_min>low+2*(int)bytes ? (int64_t)(period/32) : p->window_min<low ? -(int64_t)(period/32) : 0;
                p->window_count=0;
            }
            p->next_deadline_ns+=(uint64_t)p->adjust_ns;
            SDL_PutAudioStreamData(p->stream,converted,(int)bytes);
        }
        ++buffers_out;
    }
    p->last_output_us=now_ns()/1000;
    pthread_mutex_unlock(&p->lock);
    return data ? (int32_t)samples : 0;
}
static ABI int32_t audio_output(int32_t handle, const void *data) { return output_port(handle,data,1); }
typedef struct { int32_t handle; const void *data; } OutputParam;
static ABI int32_t audio_outputs(const OutputParam *params, uint32_t count) {
    if (!params) return ERR_INVALID_POINTER;
    if (!count || count>PORTS) return ERR_PORT_FULL;
    int32_t result=0;
    /* One period per call for all ports (FMOD feeds main and BGM together): pacing every
       port would halve the rate and starve both. */
    for (uint32_t i=0;i<count;++i) { int32_t r=output_port(params[i].handle,params[i].data,i==0); if (r<0) return r; result=r; }
    return result;
}
static ABI int32_t audio_volume(int32_t handle, int32_t flags, const int32_t *volume) {
    int32_t error=0;
    pthread_mutex_lock(&table_lock);
    Port *p=port_of(handle,&error);
    pthread_mutex_unlock(&table_lock);
    if (!p) return error;
    if (!volume) return ERR_INVALID_POINTER;
    pthread_mutex_lock(&p->lock);
    for (int c=0;c<8;++c) if (flags & (1<<c)) {
        if (volume[c]<0 || volume[c]>VOLUME_0DB) { pthread_mutex_unlock(&p->lock); return ERR_INVALID_VOLUME; }
        p->volume[c]=volume[c];
    }
    pthread_mutex_unlock(&p->lock);
    return 0;
}
static ABI int32_t audio_state(int32_t handle, PortState *state) {
    int32_t error=0;
    pthread_mutex_lock(&table_lock);
    Port *p=port_of(handle,&error);
    pthread_mutex_unlock(&table_lock);
    if (!p) return error;
    if (!state) return ERR_INVALID_POINTER;
    memset(state,0,sizeof(*state));
    switch (p->type) {
    case 2: case 3: state->output=0x40; state->channel=1; break;          /* headphone */
    case 4: state->output=0x04; state->channel=1; state->volume=127; break; /* pad speaker */
    default: {
        state->output=0x01; state->channel=(uint8_t)(p->channels>2 ? 2 : p->channels);
        /* 7.1 setting: the layout really played, so the game can see it. GOW3_AUDIO_STATE_CHANNELS=0
           keeps the 2 reported otherwise. */
        const char *report=getenv("GOW3_AUDIO_STATE_CHANNELS");
        if (p->sound_mode==SOUND_SURROUND && p->speakers>2 && !(report && !strcmp(report,"0")))
            state->channel=(uint8_t)p->speakers;
        if (state->channel!=p->reported_channels) { /* what the game is told, and whether it asks at all */
            p->reported_channels=state->channel;
            printf("Runtime: audio port %d state asked by the game: %d channels\n",(int)(p-ports),state->channel);
        }
        break;
    }
    }
    return 0;
}
static ABI int32_t audio_last_time(int32_t handle, uint64_t *time) {
    int32_t error=0;
    pthread_mutex_lock(&table_lock);
    Port *p=port_of(handle,&error);
    pthread_mutex_unlock(&table_lock);
    if (!p) return error;
    if (!time) return ERR_INVALID_POINTER;
    *time=p->last_output_us; return 0;
}
/* Pad speaker ports are played through the host output like any port; the level the game
 * picks for the controller speaker mix is validated and otherwise has no host equivalent. */
static ABI int32_t audio_pad_mix_level(int32_t handle, int32_t level) {
    int32_t error=0;
    pthread_mutex_lock(&table_lock);
    Port *p=port_of(handle,&error);
    pthread_mutex_unlock(&table_lock);
    if (!p) return error;
    if (p->type!=4) return ERR_INVALID_TYPE;
    return level>VOLUME_0DB ? (int32_t)0x80260014 : 0; /* INVALID_MIXLEVEL */
}

static const RuntimeExport exports[]={
    {"sceAudioOutSetMixLevelPadSpk",audio_pad_mix_level},
    {"sceAudioOutInit",audio_init}, {"sceAudioOutOpen",audio_open}, {"sceAudioOutClose",audio_close},
    {"sceAudioOutOutput",audio_output}, {"sceAudioOutOutputs",audio_outputs},
    {"sceAudioOutSetVolume",audio_volume}, {"sceAudioOutGetPortState",audio_state},
    {"sceAudioOutGetLastOutputTime",audio_last_time},
};
uintptr_t runtime_audio_resolve(const char *name) { return RUNTIME_LOOKUP(exports,name); }
void runtime_audio_report(void) { printf("Runtime: audio ports opened=%zu, buffers output=%zu\n",ports_opened,buffers_out); }
