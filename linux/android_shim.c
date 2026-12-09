// Linux port: the Android platform pieces the host and the Vulkan replay call, on a Linux handheld (Armada, SteamOS-like gamescope sessions) or a desktop.
//   - ANativeWindow: the front end's SDL3 window (front_linux.c makes one and hands it to nxhost_set_window, as the launcher hands its Surface)
//   - vkCreateAndroidSurfaceKHR: SDL_Vulkan_CreateSurface over that window; the instance takes SDL's surface extensions (vka_dev.c, DM_LINUX)
//   - no platform codecs (AMediaCodec answers no decoder: the host's own fallbacks run, as on a device without that decoder), no phone motion sensors
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <android/native_window.h>
#include <android/looper.h>
#include <android/sensor.h>
#include <media/NdkMediaCodec.h>
#define VK_USE_PLATFORM_ANDROID_KHR 1
#include <vulkan/vulkan.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

struct ANativeWindow { SDL_Window *w; _Atomic int refs; };
ANativeWindow *dm_linux_window_wrap(SDL_Window *w) { ANativeWindow *a = calloc(1, sizeof *a); a->w = w; atomic_store(&a->refs, 1); return a; }
int32_t ANativeWindow_getWidth(ANativeWindow *a) { int w = 0, h = 0; if (a && a->w) SDL_GetWindowSizeInPixels(a->w, &w, &h); return w; }
int32_t ANativeWindow_getHeight(ANativeWindow *a) { int w = 0, h = 0; if (a && a->w) SDL_GetWindowSizeInPixels(a->w, &w, &h); return h; }
void ANativeWindow_acquire(ANativeWindow *a) { if (a) atomic_fetch_add(&a->refs, 1); }
void ANativeWindow_release(ANativeWindow *a) { if (a) atomic_fetch_sub(&a->refs, 1); }   // the front end's window lives as long as the process
int32_t ANativeWindow_setFrameRate(ANativeWindow *a, float rate, int8_t compat) { (void)a; (void)rate; (void)compat; return 0; }   // gamescope sets the panel's rate

const char *const *dm_linux_instance_exts(uint32_t *n) { Uint32 c = 0; const char *const *e = SDL_Vulkan_GetInstanceExtensions(&c); *n = e ? c : 0; return e; }
static VkResult VKAPI_CALL lx_create_surface(VkInstance inst, const VkAndroidSurfaceCreateInfoKHR *ci, const VkAllocationCallbacks *al, VkSurfaceKHR *out) {
    ANativeWindow *a = (ANativeWindow *)ci->window;
    if (!a || !a->w || !SDL_Vulkan_CreateSurface(a->w, inst, al, out)) { fprintf(stderr, "[RED] linux: SDL_Vulkan_CreateSurface: %s\n", SDL_GetError()); return VK_ERROR_INITIALIZATION_FAILED; }
    return VK_SUCCESS;
}
PFN_vkCreateAndroidSurfaceKHR dm_linux_create_surface = lx_create_surface;

// ---- no looper, no sensors ----
ALooper *ALooper_prepare(int opts) { (void)opts; static int dummy; return (ALooper *)&dummy; }
int ALooper_pollOnce(int ms, int *fd, int *ev, void **data) { (void)fd; (void)ev; (void)data; if (ms > 0) SDL_Delay((Uint32)ms); return ALOOPER_POLL_TIMEOUT; }
void ALooper_wake(ALooper *l) { (void)l; }
ASensorManager *ASensorManager_getInstanceForPackage(const char *pkg) { (void)pkg; return NULL; }
const ASensor *ASensorManager_getDefaultSensor(ASensorManager *m, int type) { (void)m; (void)type; return NULL; }
ASensorEventQueue *ASensorManager_createEventQueue(ASensorManager *m, ALooper *l, int id, ALooper_callbackFunc cb, void *d) { (void)m; (void)l; (void)id; (void)cb; (void)d; return NULL; }
int ASensorManager_destroyEventQueue(ASensorManager *m, ASensorEventQueue *q) { (void)m; (void)q; return 0; }
int ASensorEventQueue_registerSensor(ASensorEventQueue *q, const ASensor *s, int32_t us, int64_t lat) { (void)q; (void)s; (void)us; (void)lat; return -1; }
int ASensorEventQueue_disableSensor(ASensorEventQueue *q, const ASensor *s) { (void)q; (void)s; return 0; }
long ASensorEventQueue_getEvents(ASensorEventQueue *q, ASensorEvent *e, unsigned long n) { (void)q; (void)e; (void)n; return 0; }

// ---- no platform codecs ----
const char *AMEDIAFORMAT_KEY_CHANNEL_COUNT = "channel-count", *AMEDIAFORMAT_KEY_COLOR_FORMAT = "color-format", *AMEDIAFORMAT_KEY_COLOR_RANGE = "color-range",
           *AMEDIAFORMAT_KEY_COLOR_STANDARD = "color-standard", *AMEDIAFORMAT_KEY_DISPLAY_CROP = "crop", *AMEDIAFORMAT_KEY_HEIGHT = "height", *AMEDIAFORMAT_KEY_IS_ADTS = "is-adts",
           *AMEDIAFORMAT_KEY_MAX_INPUT_SIZE = "max-input-size", *AMEDIAFORMAT_KEY_MIME = "mime", *AMEDIAFORMAT_KEY_PCM_ENCODING = "pcm-encoding",
           *AMEDIAFORMAT_KEY_SAMPLE_RATE = "sample-rate", *AMEDIAFORMAT_KEY_SLICE_HEIGHT = "slice-height", *AMEDIAFORMAT_KEY_STRIDE = "stride", *AMEDIAFORMAT_KEY_WIDTH = "width",
           *AMEDIAFORMAT_KEY_CSD_0 = "csd-0", *AMEDIAFORMAT_KEY_CSD_1 = "csd-1", *AMEDIAFORMAT_KEY_LOW_LATENCY = "low-latency", *AMEDIAFORMAT_KEY_OPERATING_RATE = "operating-rate",
           *AMEDIAFORMAT_KEY_PRIORITY = "priority";
struct AMediaFormat { int unused; };
AMediaFormat *AMediaFormat_new(void) { return calloc(1, sizeof(AMediaFormat)); }
media_status_t AMediaFormat_delete(AMediaFormat *f) { free(f); return AMEDIA_OK; }
void AMediaFormat_setInt32(AMediaFormat *f, const char *n, int32_t v) { (void)f; (void)n; (void)v; }
void AMediaFormat_setString(AMediaFormat *f, const char *n, const char *v) { (void)f; (void)n; (void)v; }
void AMediaFormat_setBuffer(AMediaFormat *f, const char *n, const void *d, size_t s) { (void)f; (void)n; (void)d; (void)s; }
bool AMediaFormat_getInt32(AMediaFormat *f, const char *n, int32_t *o) { (void)f; (void)n; (void)o; return false; }
bool AMediaFormat_getRect(AMediaFormat *f, const char *n, int32_t *l, int32_t *t, int32_t *r, int32_t *b) { (void)f; (void)n; (void)l; (void)t; (void)r; (void)b; return false; }
AMediaCodec *AMediaCodec_createDecoderByType(const char *mime) {
    static _Atomic int said; if (!atomic_exchange(&said, 1)) fprintf(stderr, "[RED] linux: no platform decoder for %s (no AMediaCodec on Linux)\n", mime ? mime : "?");
    return NULL;
}
AMediaCodec *AMediaCodec_createCodecByName(const char *name) { return AMediaCodec_createDecoderByType(name); }
media_status_t AMediaCodec_delete(AMediaCodec *c) { (void)c; return AMEDIA_OK; }
media_status_t AMediaCodec_configure(AMediaCodec *c, const AMediaFormat *f, ANativeWindow *w, AMediaCrypto *k, uint32_t fl) { (void)c; (void)f; (void)w; (void)k; (void)fl; return AMEDIA_ERROR_UNSUPPORTED; }
media_status_t AMediaCodec_start(AMediaCodec *c) { (void)c; return AMEDIA_ERROR_UNSUPPORTED; }
media_status_t AMediaCodec_stop(AMediaCodec *c) { (void)c; return AMEDIA_OK; }
media_status_t AMediaCodec_flush(AMediaCodec *c) { (void)c; return AMEDIA_OK; }
ssize_t AMediaCodec_dequeueInputBuffer(AMediaCodec *c, int64_t t) { (void)c; (void)t; return -1; }
uint8_t *AMediaCodec_getInputBuffer(AMediaCodec *c, size_t i, size_t *s) { (void)c; (void)i; if (s) *s = 0; return NULL; }
media_status_t AMediaCodec_queueInputBuffer(AMediaCodec *c, size_t i, off_t o, size_t s, uint64_t t, uint32_t f) { (void)c; (void)i; (void)o; (void)s; (void)t; (void)f; return AMEDIA_ERROR_UNSUPPORTED; }
ssize_t AMediaCodec_dequeueOutputBuffer(AMediaCodec *c, AMediaCodecBufferInfo *i, int64_t t) { (void)c; (void)i; (void)t; return AMEDIACODEC_INFO_TRY_AGAIN_LATER; }
uint8_t *AMediaCodec_getOutputBuffer(AMediaCodec *c, size_t i, size_t *s) { (void)c; (void)i; if (s) *s = 0; return NULL; }
AMediaFormat *AMediaCodec_getOutputFormat(AMediaCodec *c) { (void)c; return AMediaFormat_new(); }
media_status_t AMediaCodec_releaseOutputBuffer(AMediaCodec *c, size_t i, bool r) { (void)c; (void)i; (void)r; return AMEDIA_OK; }
media_status_t AMediaCodec_getName(AMediaCodec *c, char **o) { (void)c; if (o) *o = NULL; return AMEDIA_ERROR_UNSUPPORTED; }
void AMediaCodec_releaseName(AMediaCodec *c, char *n) { (void)c; (void)n; }
