// Linux port: there is no Java VM. The companion's JNI entry points still compile (nothing calls them); the table has only the calls their bodies name
#pragma once
#include <stdint.h>
typedef int32_t jint; typedef int64_t jlong; typedef float jfloat; typedef uint8_t jboolean; typedef int8_t jbyte; typedef jint jsize;
typedef void *jobject; typedef jobject jclass, jstring, jarray, jfloatArray, jintArray, jlongArray, jbyteArray;
struct JNINativeInterface_ { jsize (*GetArrayLength)(void *, jarray); void (*SetFloatArrayRegion)(void *, jfloatArray, jsize, jsize, const jfloat *); };
typedef const struct JNINativeInterface_ *JNIEnv;
#define JNIEXPORT __attribute__((visibility("default")))
#define JNICALL
#define JNI_TRUE 1
#define JNI_FALSE 0
