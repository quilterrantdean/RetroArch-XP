/* Reset failure and partial initialization can repeat resource cleanup;
 * a frame texture lent to the core is unlocked, and the cached frame
 * retired if it lies in it, before the texture goes. One that does not -
 * the core's own, which a software filter drew into the loan from - is
 * kept, to be drawn again under the menu. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct resource { unsigned releases; };
typedef struct resource *LPDIRECT3DVERTEXBUFFER8;
typedef struct resource *LPDIRECT3DTEXTURE8;
typedef struct
{
   void *tex, *vertex_buf;
   unsigned char *lent;
   const unsigned char *held;
   unsigned tex_dims, lent_pitch;
} d3d8_renderchain_t;
typedef unsigned char uint8_t;
#define VIDEO_SCALE_H(dims) ((dims) >> 16)
typedef struct
{
   void *renderchain_data;
   struct { void *buffer, *decl; } menu_display;
} d3d8_video_t;

static unsigned failures;
#define CHECK(x) do { if (!(x)) { failures++; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static void release(struct resource *resource)
{
   CHECK(resource != NULL);
   if (resource)
   {
      CHECK(resource->releases == 0);
      resource->releases++;
   }
}
static unsigned unlocks, retires, retired_before_release;
static void unlock(struct resource *resource)
{
   CHECK(resource && !resource->releases);
   unlocks++;
}
static const unsigned char *cached;
static int try_refused;
static void video_driver_cached_frame_retire(void)
{
   cached = NULL;
   retires++;
}
static int video_driver_cached_frame_try_retire(const void *data, size_t size)
{
   const unsigned char *base = (const unsigned char*)data;
   CHECK(base != NULL && size != 0);
   if (try_refused)
      return 0;
   retires++;
   if (cached && cached >= base && cached < base + size)
      cached = NULL;
   return 1;
}
static void release_texture(struct resource *resource)
{
   if (retires)
      retired_before_release++;
   release(resource);
}
#define IDirect3DTexture8_UnlockRect(p, level) unlock(p)
#define IDirect3DTexture8_Release(p) release_texture(p)
#define IDirect3DVertexBuffer8_Release(p) release(p)
#include "driver_code.inc"

int main(void)
{
   unsigned mask;
   d3d8_deinitialize(NULL);
   for (mask = 0; mask < 16; mask++)
   {
      struct resource texture = { 0 }, vertex = { 0 }, menu = { 0 }, replacement = { 0 };
      d3d8_video_t video;
      d3d8_renderchain_t *chain = NULL;
      memset(&video, 0, sizeof(video));
      if (mask & 8)
      {
         chain = (d3d8_renderchain_t*)calloc(1, sizeof(*chain));
         if (!chain)
            return 1;
         chain->tex        = (mask & 1) ? &texture : NULL;
         chain->vertex_buf = (mask & 2) ? &vertex : NULL;
         video.renderchain_data = chain;
      }
      video.menu_display.buffer = (mask & 4) ? &menu : NULL;
      video.menu_display.decl   = &menu;
      d3d8_deinitialize(&video);
      CHECK(video.renderchain_data == NULL);
      CHECK(video.menu_display.buffer == NULL && video.menu_display.decl == NULL);
      /* Restore releases resources; a failed reset releases them again. */
      d3d8_deinitialize(&video);
      CHECK(texture.releases == ((mask & 8) && (mask & 1) ? 1U : 0U));
      CHECK(vertex.releases == ((mask & 8) && (mask & 2) ? 1U : 0U));
      CHECK(menu.releases == ((mask & 4) ? 1U : 0U));
      video.menu_display.buffer = &replacement;
      d3d8_deinitialize(&video);
      d3d8_deinitialize(&video);
      CHECK(replacement.releases == 1);
   }
   /* A loan out, and a frame held in the texture */
   {
      struct resource texture = { 0 };
      static unsigned char bits[16], own[16];
      d3d8_video_t video;
      d3d8_renderchain_t *chain = (d3d8_renderchain_t*)calloc(1, sizeof(*chain));
      if (!chain)
         return 1;
      memset(&video, 0, sizeof(video));
      chain->tex        = &texture;
      chain->lent       = bits;
      chain->lent_pitch = 4;
      chain->tex_dims   = 4u << 16 | 4u;
      video.renderchain_data = chain;
      cached  = bits + 4;
      unlocks = retires = retired_before_release = 0;
      d3d8_deinitialize(&video);
      CHECK(unlocks == 1 && retires == 1 && retired_before_release == 1);
      CHECK(texture.releases == 1 && !cached);
      chain = (d3d8_renderchain_t*)calloc(1, sizeof(*chain));
      if (!chain)
         return 1;
      texture.releases  = 0;
      chain->tex        = &texture;
      chain->held       = bits;
      chain->lent_pitch = 4;
      chain->tex_dims   = 4u << 16 | 4u;
      video.renderchain_data = chain;
      /* A filter drew @bits from the core's own frame */
      cached  = own;
      unlocks = retires = 0;
      d3d8_deinitialize(&video);
      CHECK(!unlocks && retires == 1 && texture.releases == 1);
      CHECK(cached == own);
      /* No telling who reads it: forgotten, whoever it is of */
      chain = (d3d8_renderchain_t*)calloc(1, sizeof(*chain));
      if (!chain)
         return 1;
      texture.releases  = 0;
      chain->tex        = &texture;
      chain->held       = bits;
      chain->lent_pitch = 4;
      chain->tex_dims   = 4u << 16 | 4u;
      video.renderchain_data = chain;
      try_refused = 1;
      retires     = 0;
      d3d8_deinitialize(&video);
      CHECK(retires == 1 && !cached && texture.releases == 1);
   }
   if (!failures)
      puts("ok: D3D8 partial initialization, repeated cleanup and replacement resources");
   return failures ? 1 : 0;
}
