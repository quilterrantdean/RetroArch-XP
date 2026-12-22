#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdarg.h>
#include "xp_rcheevos_shims.h"

int clock_gettime(int clk_id, struct timespec *tp)
{
   if (!tp)
      return -1;
#ifdef CLOCK_REALTIME
   if (clk_id == CLOCK_REALTIME)
#else
   if (clk_id == 0)
#endif
   {
      FILETIME ft;
      ULARGE_INTEGER ui;
      unsigned long long t;
      GetSystemTimeAsFileTime(&ft);
      ui.LowPart = ft.dwLowDateTime;
      ui.HighPart = ft.dwHighDateTime;
      t = ui.QuadPart - 116444736000000000ULL;
      tp->tv_sec = (time_t)(t / 10000000ULL);
      tp->tv_nsec = (long)((t % 10000000ULL) * 100ULL);
      return 0;
   }
   else
   {
      static LARGE_INTEGER freq;
      LARGE_INTEGER now;
      if (freq.QuadPart == 0 && !QueryPerformanceFrequency(&freq))
      {
         DWORD ms = GetTickCount();
         tp->tv_sec = (time_t)(ms / 1000UL);
         tp->tv_nsec = (long)((ms % 1000UL) * 1000000L);
         return 0;
      }
      QueryPerformanceCounter(&now);
      tp->tv_sec = (time_t)((unsigned long long)now.QuadPart / (unsigned long long)freq.QuadPart);
      tp->tv_nsec = (long)(((unsigned long long)(now.QuadPart % freq.QuadPart) * 1000000000ULL) / (unsigned long long)freq.QuadPart);
      return 0;
   }
}

int xp_strcpy_s(char *dst, size_t dstsz, const char *src)
{
   size_t len;
   if (!dst || dstsz == 0)
      return 22;
   if (!src)
   {
      dst[0] = '\0';
      return 22;
   }
   len = strlen(src);
   if (len >= dstsz)
   {
      dst[0] = '\0';
      return 34;
   }
   memcpy(dst, src, len + 1);
   return 0;
}

int xp_vsprintf_s(char *buf, size_t bufsz, const char *fmt, va_list ap)
{
   int r;
   if (!buf || bufsz == 0 || !fmt)
      return -1;
   r = vsnprintf(buf, bufsz, fmt, ap);
   buf[bufsz - 1] = '\0';
   if (r < 0 || (size_t)r >= bufsz)
      return -1;
   return r;
}

int xp_vsnprintf_s(char *buf, size_t bufsz, size_t count, const char *fmt, va_list ap)
{
   int r;
   size_t limit;
   if (!buf || bufsz == 0 || !fmt)
      return -1;
   limit = bufsz;
   if (count != (size_t)-1 && count < limit - 1)
      limit = count + 1;
   r = vsnprintf(buf, limit, fmt, ap);
   buf[bufsz - 1] = '\0';
   if (r < 0 || (size_t)r >= bufsz)
      return -1;
   return r;
}

int xp_gmtime_s(struct tm *dst, const time_t *t)
{
   struct tm *src;
   if (!dst || !t)
      return 22;
   src = gmtime(t);
   if (!src)
      return 22;
   *dst = *src;
   return 0;
}
