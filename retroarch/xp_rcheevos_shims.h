#ifndef XP_RCHEEVOS_SHIMS_H
#define XP_RCHEEVOS_SHIMS_H
#include <stdarg.h>
#include <stddef.h>
#include <time.h>
#ifdef __cplusplus
extern "C" {
#endif
int xp_strcpy_s(char *dst, size_t dstsz, const char *src);
int xp_vsprintf_s(char *buf, size_t bufsz, const char *fmt, va_list ap);
int xp_vsnprintf_s(char *buf, size_t bufsz, size_t count, const char *fmt, va_list ap);
int xp_gmtime_s(struct tm *dst, const time_t *t);
#ifdef __cplusplus
}
#endif
#endif
