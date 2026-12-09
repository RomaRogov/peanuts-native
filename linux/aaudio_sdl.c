// Linux port: AAudio's output stream (as hle_audio.c uses it) on SDL3 audio. AAudio pulls: the stream calls the host's data callback for each burst. SDL3 asks
// for data through a stream's get callback, in PipeWire's period (1024 frames at 48 kHz on Armada, 21 ms). Answering only what SDL asks for left nothing in
// hand between periods and underran (nx2android's Linux port measured 6% of periods short), so this keeps a cushion: each get callback renders whole bursts
// (5 ms) until the SDL stream holds the request plus 40 ms, the first time from silence. DM_AUDIO_CUSHION_MS changes the cushion.
#include <aaudio/AAudio.h>
#include <SDL3/SDL.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct AAudioStreamBuilderStruct { int32_t rate, ch; aaudio_format_t fmt; aaudio_performance_mode_t perf; aaudio_sharing_mode_t share; AAudioStream_dataCallback cb; void *cu; AAudioStream_errorCallback ecb; void *eu; };
struct AAudioStreamStruct { struct AAudioStreamBuilderStruct b; SDL_AudioStream *s; _Atomic int state; int frame_bytes, burst, cushion; uint8_t *buf; };

aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder **b) { *b = calloc(1, sizeof **b); if (!*b) return AAUDIO_ERROR_NO_MEMORY; (*b)->rate = 48000; (*b)->ch = 2; (*b)->fmt = AAUDIO_FORMAT_PCM_I16; return AAUDIO_OK; }
void AAudioStreamBuilder_setDirection(AAudioStreamBuilder *b, aaudio_direction_t d) { (void)b; (void)d; }
void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder *b, int32_t rate) { if (rate > 0) b->rate = rate; }
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder *b, int32_t n) { if (n > 0) b->ch = n; }
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder *b, aaudio_format_t f) { b->fmt = f; }
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder *b, aaudio_sharing_mode_t m) { b->share = m; }
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder *b, aaudio_performance_mode_t m) { b->perf = m; }
void AAudioStreamBuilder_setUsage(AAudioStreamBuilder *b, aaudio_usage_t u) { (void)b; (void)u; }
void AAudioStreamBuilder_setContentType(AAudioStreamBuilder *b, aaudio_content_type_t c) { (void)b; (void)c; }
void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder *b, AAudioStream_dataCallback cb, void *user) { b->cb = cb; b->cu = user; }
void AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder *b, AAudioStream_errorCallback cb, void *user) { b->ecb = cb; b->eu = user; }
aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder *b) { free(b); return AAUDIO_OK; }

static void SDLCALL get_cb(void *u, SDL_AudioStream *st, int additional, int total) {
    (void)total; AAudioStream *s = u;
    if (atomic_load(&s->state) != AAUDIO_STREAM_STATE_STARTED || !s->b.cb) return;
    int want = additional + s->cushion, have = SDL_GetAudioStreamQueued(st);
    while (have < want) {
        memset(s->buf, 0, (size_t)s->burst * s->frame_bytes);
        if (s->b.cb(s, s->b.cu, s->buf, s->burst) == AAUDIO_CALLBACK_RESULT_STOP) { atomic_store(&s->state, AAUDIO_STREAM_STATE_STOPPED); break; }
        SDL_PutAudioStreamData(st, s->buf, s->burst * s->frame_bytes); have += s->burst * s->frame_bytes;
    }
}
aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder *b, AAudioStream **out) {
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) { fprintf(stderr, "[RED] linux audio: SDL audio: %s\n", SDL_GetError()); return AAUDIO_ERROR_UNAVAILABLE; }
    AAudioStream *s = calloc(1, sizeof *s); if (!s) return AAUDIO_ERROR_NO_MEMORY;
    s->b = *b; if (s->b.fmt == AAUDIO_FORMAT_UNSPECIFIED) s->b.fmt = AAUDIO_FORMAT_PCM_I16;
    SDL_AudioSpec sp = {s->b.fmt == AAUDIO_FORMAT_PCM_FLOAT ? SDL_AUDIO_F32 : SDL_AUDIO_S16, s->b.ch, s->b.rate};
    s->frame_bytes = s->b.ch * (s->b.fmt == AAUDIO_FORMAT_PCM_FLOAT ? 4 : 2); s->burst = s->b.rate / 200;   // 5 ms
    const char *e = getenv("DM_AUDIO_CUSHION_MS"); int ms = e ? atoi(e) : 40; s->cushion = s->b.rate / 1000 * (ms > 0 ? ms : 0) * s->frame_bytes;
    s->buf = malloc((size_t)s->burst * s->frame_bytes);
    s->s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &sp, get_cb, s);
    if (!s->s || !s->buf) { fprintf(stderr, "[RED] linux audio: SDL_OpenAudioDeviceStream: %s\n", SDL_GetError()); free(s->buf); free(s); return AAUDIO_ERROR_UNAVAILABLE; }
    atomic_store(&s->state, AAUDIO_STREAM_STATE_OPEN);
    fprintf(stderr, "linux audio: SDL %s, %d Hz, %d channels, %s, bursts of %d frames, cushion %d ms\n", SDL_GetCurrentAudioDriver(), s->b.rate, s->b.ch,
            s->b.fmt == AAUDIO_FORMAT_PCM_FLOAT ? "float" : "16-bit", s->burst, ms);
    *out = s; return AAUDIO_OK;
}
aaudio_result_t AAudioStream_requestStart(AAudioStream *s) { atomic_store(&s->state, AAUDIO_STREAM_STATE_STARTED); SDL_ResumeAudioStreamDevice(s->s); return AAUDIO_OK; }
aaudio_result_t AAudioStream_requestStop(AAudioStream *s) {
    SDL_LockAudioStream(s->s); atomic_store(&s->state, AAUDIO_STREAM_STATE_STOPPED); SDL_UnlockAudioStream(s->s);   // the lock: a running get callback has returned
    SDL_PauseAudioStreamDevice(s->s); SDL_ClearAudioStream(s->s); return AAUDIO_OK;
}
aaudio_result_t AAudioStream_close(AAudioStream *s) { if (!s) return AAUDIO_ERROR_NULL; AAudioStream_requestStop(s); SDL_DestroyAudioStream(s->s); free(s->buf); free(s); return AAUDIO_OK; }
aaudio_stream_state_t AAudioStream_getState(AAudioStream *s) { return atomic_load(&s->state); }
aaudio_result_t AAudioStream_waitForStateChange(AAudioStream *s, aaudio_stream_state_t in, aaudio_stream_state_t *next, int64_t timeout_ns) {
    for (int64_t t = 0; ; t += 1000000) {
        aaudio_stream_state_t st = atomic_load(&s->state);
        if (st != in) { if (next) *next = st; return AAUDIO_OK; }
        if (t >= timeout_ns) { if (next) *next = st; return AAUDIO_ERROR_TIMEOUT; }
        struct timespec ts = {0, 1000000}; nanosleep(&ts, NULL);
    }
}
int32_t AAudioStream_getSampleRate(AAudioStream *s) { return s->b.rate; }
int32_t AAudioStream_getFramesPerBurst(AAudioStream *s) { return s->burst; }
int32_t AAudioStream_getBufferCapacityInFrames(AAudioStream *s) { return s->b.rate / 5; }
aaudio_result_t AAudioStream_setBufferSizeInFrames(AAudioStream *s, int32_t frames) { (void)s; return frames; }
int32_t AAudioStream_getDeviceId(AAudioStream *s) { (void)s; return 0; }
aaudio_sharing_mode_t AAudioStream_getSharingMode(AAudioStream *s) { (void)s; return AAUDIO_SHARING_MODE_SHARED; }
aaudio_performance_mode_t AAudioStream_getPerformanceMode(AAudioStream *s) { return s->b.perf; }
const char *AAudio_convertResultToText(aaudio_result_t r) { static char b[32]; snprintf(b, sizeof b, "AAUDIO_RESULT %d", r); return r ? b : "AAUDIO_OK"; }
const char *AAudio_convertStreamStateToText(aaudio_stream_state_t s) { static const char *n[] = {"UNINITIALIZED", "UNKNOWN", "OPEN", "STARTING", "STARTED", "PAUSING", "PAUSED", "FLUSHING", "FLUSHED", "STOPPING", "STOPPED", "CLOSING", "CLOSED", "DISCONNECTED"}; return s >= 0 && s < 14 ? n[s] : "?"; }
