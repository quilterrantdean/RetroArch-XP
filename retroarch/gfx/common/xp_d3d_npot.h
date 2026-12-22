#ifndef XP_D3D_NPOT_H
#define XP_D3D_NPOT_H

#include <stddef.h>
#include <stdint.h>

static __inline int xp_is_pow2(unsigned v)
{
   return v != 0u && (v & (v - 1u)) == 0u;
}

static __inline unsigned xp_pow2_clamp(unsigned v, unsigned max_dim)
{
   unsigned p = 1u;
   while (p < v && p < 0x80000000u)
      p <<= 1;
   if (max_dim > 0u)
   {
      while (p > max_dim && p > 1u)
         p >>= 1;
   }
   return p;
}

/* Channel-independent bilinear resample for packed 32-bit pixels (ARGB/BGRA/RGBA). */
static __inline void xp_bilinear_resample_u32(
      uint32_t *dst, unsigned dst_pitch_px,
      unsigned dst_w, unsigned dst_h,
      const uint32_t *src, unsigned src_w, unsigned src_h)
{
   unsigned x, y;
   long long max_sx, max_sy;
   if (!dst || !src || !dst_w || !dst_h || !src_w || !src_h)
      return;
   max_sx = (long long)(src_w - 1u) << 16;
   max_sy = (long long)(src_h - 1u) << 16;
   for (y = 0; y < dst_h; y++)
   {
      long long sy = ((long long)(2u * y + 1u) * (long long)src_h - (long long)dst_h)
         * 32768LL / (long long)dst_h;
      unsigned y0, y1, fy, wy0, wy1;
      const uint32_t *row0, *row1;
      uint32_t *out = dst + (size_t)y * (size_t)dst_pitch_px;
      if (sy < 0)
         sy = 0;
      else if (sy > max_sy)
         sy = max_sy;
      y0 = (unsigned)(sy >> 16);
      y1 = (y0 + 1u < src_h) ? (y0 + 1u) : (src_h - 1u);
      fy = (unsigned)((sy >> 8) & 0xFFu);
      wy0 = 256u - fy;
      wy1 = fy;
      row0 = src + (size_t)y0 * (size_t)src_w;
      row1 = src + (size_t)y1 * (size_t)src_w;
      for (x = 0; x < dst_w; x++)
      {
         long long sx = ((long long)(2u * x + 1u) * (long long)src_w - (long long)dst_w)
            * 32768LL / (long long)dst_w;
         unsigned x0, x1, fx, wx0, wx1;
         unsigned w00, w10, w01, w11;
         uint32_t p00, p10, p01, p11;
         unsigned b, g, r, a;
         if (sx < 0)
            sx = 0;
         else if (sx > max_sx)
            sx = max_sx;
         x0 = (unsigned)(sx >> 16);
         x1 = (x0 + 1u < src_w) ? (x0 + 1u) : (src_w - 1u);
         fx = (unsigned)((sx >> 8) & 0xFFu);
         wx0 = 256u - fx;
         wx1 = fx;
         w00 = wx0 * wy0;
         w10 = wx1 * wy0;
         w01 = wx0 * wy1;
         w11 = wx1 * wy1;
         p00 = row0[x0];
         p10 = row0[x1];
         p01 = row1[x0];
         p11 = row1[x1];
         b = ((p00 & 0xFFu) * w00 + (p10 & 0xFFu) * w10
            + (p01 & 0xFFu) * w01 + (p11 & 0xFFu) * w11 + 32768u) >> 16;
         g = (((p00 >> 8) & 0xFFu) * w00 + ((p10 >> 8) & 0xFFu) * w10
            + ((p01 >> 8) & 0xFFu) * w01 + ((p11 >> 8) & 0xFFu) * w11 + 32768u) >> 16;
         r = (((p00 >> 16) & 0xFFu) * w00 + ((p10 >> 16) & 0xFFu) * w10
            + ((p01 >> 16) & 0xFFu) * w01 + ((p11 >> 16) & 0xFFu) * w11 + 32768u) >> 16;
         a = (((p00 >> 24) & 0xFFu) * w00 + ((p10 >> 24) & 0xFFu) * w10
            + ((p01 >> 24) & 0xFFu) * w01 + ((p11 >> 24) & 0xFFu) * w11 + 32768u) >> 16;
         out[x] = b | (g << 8) | (r << 16) | (a << 24);
      }
   }
}

#endif
