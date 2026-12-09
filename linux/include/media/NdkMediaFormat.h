// Linux port: no platform codecs (linux/android_shim.c: AMediaCodec_createDecoderByType answers NULL, so H.264 / AAC movies and audio fall back as on a device
// without that decoder). The declarations are the NDK's
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
typedef int32_t media_status_t;
enum { AMEDIA_OK = 0, AMEDIA_ERROR_UNKNOWN = -10000, AMEDIA_ERROR_UNSUPPORTED = -10003 };
typedef struct AMediaFormat AMediaFormat;
extern const char *AMEDIAFORMAT_KEY_CHANNEL_COUNT, *AMEDIAFORMAT_KEY_COLOR_FORMAT, *AMEDIAFORMAT_KEY_COLOR_RANGE, *AMEDIAFORMAT_KEY_COLOR_STANDARD,
                  *AMEDIAFORMAT_KEY_DISPLAY_CROP, *AMEDIAFORMAT_KEY_HEIGHT, *AMEDIAFORMAT_KEY_IS_ADTS, *AMEDIAFORMAT_KEY_MAX_INPUT_SIZE, *AMEDIAFORMAT_KEY_MIME,
                  *AMEDIAFORMAT_KEY_PCM_ENCODING, *AMEDIAFORMAT_KEY_SAMPLE_RATE, *AMEDIAFORMAT_KEY_SLICE_HEIGHT, *AMEDIAFORMAT_KEY_STRIDE, *AMEDIAFORMAT_KEY_WIDTH,
                  *AMEDIAFORMAT_KEY_CSD_0, *AMEDIAFORMAT_KEY_CSD_1, *AMEDIAFORMAT_KEY_LOW_LATENCY, *AMEDIAFORMAT_KEY_OPERATING_RATE, *AMEDIAFORMAT_KEY_PRIORITY;
AMediaFormat *AMediaFormat_new(void);
media_status_t AMediaFormat_delete(AMediaFormat *f);
void AMediaFormat_setInt32(AMediaFormat *f, const char *name, int32_t v);
void AMediaFormat_setString(AMediaFormat *f, const char *name, const char *v);
void AMediaFormat_setBuffer(AMediaFormat *f, const char *name, const void *data, size_t size);
bool AMediaFormat_getInt32(AMediaFormat *f, const char *name, int32_t *out);
bool AMediaFormat_getRect(AMediaFormat *f, const char *name, int32_t *l, int32_t *t, int32_t *r, int32_t *b);
