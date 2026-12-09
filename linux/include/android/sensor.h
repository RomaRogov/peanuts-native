// Linux port: no phone motion sensors (linux/android_shim.c: no sensor manager, so the host's motion stays off)
#pragma once
#include <stdint.h>
#include <android/looper.h>
typedef struct ASensor ASensor; typedef struct ASensorManager ASensorManager; typedef struct ASensorEventQueue ASensorEventQueue;
enum { ASENSOR_TYPE_ACCELEROMETER = 1, ASENSOR_TYPE_GYROSCOPE = 4 };
typedef struct { float v[3]; int8_t status; uint8_t reserved[3]; } ASensorVector;
typedef struct ASensorEvent { int32_t version, sensor, type, reserved0; int64_t timestamp; union { float data[16]; ASensorVector vector, acceleration, gyro; }; uint32_t flags; int32_t reserved1[3]; } ASensorEvent;
ASensorManager *ASensorManager_getInstanceForPackage(const char *pkg);
const ASensor *ASensorManager_getDefaultSensor(ASensorManager *m, int type);
ASensorEventQueue *ASensorManager_createEventQueue(ASensorManager *m, ALooper *l, int ident, ALooper_callbackFunc cb, void *data);
int ASensorManager_destroyEventQueue(ASensorManager *m, ASensorEventQueue *q);
int ASensorEventQueue_registerSensor(ASensorEventQueue *q, const ASensor *s, int32_t us, int64_t latency);
int ASensorEventQueue_disableSensor(ASensorEventQueue *q, const ASensor *s);
long ASensorEventQueue_getEvents(ASensorEventQueue *q, ASensorEvent *ev, unsigned long n);
