// Linux port: an ANativeWindow is the SDL3 window the front end opens (linux/android_shim.c). The Vulkan replay asks only for its size and makes its surface
// through vkCreateAndroidSurfaceKHR, which the Linux build points at SDL_Vulkan_CreateSurface (dm_linux_vk_hooks).
#pragma once
#include <stdint.h>
typedef struct ANativeWindow ANativeWindow;
enum { ANATIVEWINDOW_FRAME_RATE_COMPATIBILITY_DEFAULT = 0, ANATIVEWINDOW_FRAME_RATE_COMPATIBILITY_FIXED_SOURCE = 1 };
int32_t ANativeWindow_getWidth(ANativeWindow *w);
int32_t ANativeWindow_getHeight(ANativeWindow *w);
void ANativeWindow_acquire(ANativeWindow *w);
void ANativeWindow_release(ANativeWindow *w);
int32_t ANativeWindow_setFrameRate(ANativeWindow *w, float rate, int8_t compat);
