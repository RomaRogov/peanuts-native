// Linux port: Android's log goes to stderr, which the front end sends to <game folder>/log.txt as the Android launcher does (nxlaunch.c).
#pragma once
#include <stdio.h>
#include <stdarg.h>
typedef enum android_LogPriority { ANDROID_LOG_UNKNOWN, ANDROID_LOG_DEFAULT, ANDROID_LOG_VERBOSE, ANDROID_LOG_DEBUG, ANDROID_LOG_INFO, ANDROID_LOG_WARN, ANDROID_LOG_ERROR, ANDROID_LOG_FATAL, ANDROID_LOG_SILENT } android_LogPriority;
static inline int __android_log_write(int prio, const char *tag, const char *text) { (void)prio; return fprintf(stderr, "[%s] %s\n", tag ? tag : "", text ? text : ""); }
static inline int __android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap) { (void)prio; fprintf(stderr, "[%s] ", tag ? tag : ""); int n = vfprintf(stderr, fmt, ap); fputc('\n', stderr); return n; }
static inline int __android_log_print(int prio, const char *tag, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int n = __android_log_vprint(prio, tag, fmt, ap); va_end(ap); return n; }
static inline void __android_log_assert(const char *cond, const char *tag, const char *fmt, ...) { (void)cond; va_list ap; va_start(ap, fmt); __android_log_vprint(ANDROID_LOG_FATAL, tag, fmt, ap); va_end(ap); __builtin_trap(); }
