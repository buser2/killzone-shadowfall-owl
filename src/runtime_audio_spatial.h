/* OWL: the 7.1 stream of Windows spatial sound (src/runtime_audio_spatial.c). */
#ifndef RUNTIME_AUDIO_SPATIAL_H
#define RUNTIME_AUDIO_SPATIAL_H
#include <SDL3/SDL.h>
/* Plays `feed` (float 48 kHz FL FR FC LFE BL BR SL SR, bound to no device) on a 7.1 spatial audio
 * stream of the default device, started with the first feed. 0: not available, *why says why. */
int audio_spatial_add(SDL_AudioStream *feed, const char **why);
/* Before the feed is destroyed; the last one stops the stream. */
void audio_spatial_remove(SDL_AudioStream *feed);
/* 0 once the stream has died (device changed or removed, spatial sound turned off). */
int audio_spatial_alive(void);
#endif
