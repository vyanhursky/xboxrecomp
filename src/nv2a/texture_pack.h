#ifndef RECOMP_TEXTURE_PACK_H
#define RECOMP_TEXTURE_PACK_H
#include <stdint.h>
#include "../d3d/d3d8_xbox.h"

/* Source dimensions/stride remain guest properties. Replacements never alter them. */
typedef struct RecompTextureSource {
    uint32_t address, format, width, height, row_texels;
    const void *data;
    uint32_t bytes, stride, row_bytes, rows;
    const void *palette;
    uint32_t palette_entries;
} RecompTextureSource;
#ifdef __cplusplus
extern "C" {
#endif

typedef int (*RecompTextureSample)(void *user, uint32_t x, uint32_t y, uint32_t *argb);
/* Render-thread-only, address-scoped host textures. Register copies the BGRA
 * pixels and builds independent-channel mips; 1x–8x, at most 2048px. Owner must
 * clear before freeing/reusing/repainting its guest source (including palette).
 * Formats 0x06/0x12 BGRA and 0x0b indexed are supported; indexed binds require
 * a valid palette descriptor, but replacements are already composed BGRA.
 * Clear retires GPU objects until
 * the next bind/shutdown, and does not affect ordinary content-addressed packs.
 * At most 32 sources / 256 MiB of host pixels, sharing the pack GPU cache budget.
 * Returns 0 on invalid input, duplicate address or budget/allocation failure. */
int texture_pack_memory_register(uint32_t owner,uint32_t address,uint32_t format,
        uint32_t native_width,uint32_t native_height,const uint8_t *bgra,uint32_t width,uint32_t height);
void texture_pack_memory_clear(uint32_t owner);
int texture_pack_active(void);
/* The application supplies linear BGRA for an exact 32/128 indexed source at
 * 3x its native edge, or returns zero for a miss. Register before rendering.
 * Call changed when the first stored portrait is available or new art is published. */
typedef int (*RecompPortraitLoader)(const RecompTextureSource *source, uint8_t *bgra);
void texture_pack_set_portrait_loader(RecompPortraitLoader loader);
void texture_pack_portrait_changed(void);
int texture_pack_portraits_active(void);
/* source_sig is only a hint for a recent miss. A hit always matches exact bytes. */
int texture_pack_bind_portrait(IDirect3DDevice8 *device, unsigned stage,
                               const RecompTextureSource *source, uint32_t source_sig);
/* Named CPU compositor opt-in declared by a valid enabled pack's [pack]
 * compositor key. Static GPU replacement does not require this marker. */
int texture_pack_compositor(const char *kind);
int texture_pack_hash(const RecompTextureSource *source, char out[65]);
/* Render-thread-only CPU image lookup for host-side composition. Uses the same
 * enabled-pack precedence and validated paths as GPU replacement. PNG only;
 * dimensions must be a uniform integer 1x..8x of the supplied native shape,
 * at most 2048px. Returns malloc-owned BGRA (caller frees), NULL on any miss or
 * failure; no GPU state, source cache or guest memory is changed. */
uint8_t *texture_pack_source_png(const char *id,uint32_t native_width,uint32_t native_height,
                               uint32_t *width,uint32_t *height);
int texture_pack_bind(IDirect3DDevice8 *device, unsigned stage,
                      const RecompTextureSource *source, RecompTextureSample sample, void *user);
void texture_pack_shutdown(IDirect3DDevice8 *device);
/* Widescreen side slabs ([wide] in a manifest) of the source texture_pack_bind last saw on
 * `stage`: their shifts in source texels (up to max), 0 when it has none. wide_bind sets slab
 * `slab` on the stage; 0 while it is still loading or was rejected. */
int texture_pack_wide_slabs(unsigned stage, int *dt, unsigned max);
int texture_pack_wide_bind(IDirect3DDevice8 *device, unsigned stage, unsigned slab);
/* Optional application policy for side replays. Return nonzero to replay the central draw's
 * current texture instead of a manifest slab. The callback runs on the render thread; register
 * it before rendering starts. No filter preserves normal pack behavior. source_binding includes
 * the original-texture fallback while an asynchronous replacement is loading. */
typedef int (*RecompWideReplayFilter)(const char *source_id, int offset, void *user);
void texture_pack_set_wide_replay_filter(RecompWideReplayFilter filter, void *user);
int texture_pack_wide_bind_source(IDirect3DDevice8 *device, unsigned stage, unsigned slab,
                                  IDirect3DBaseTexture8 *source_binding);
/* With a widescreen picture, an anchor's inner: slab is bound in place of its replacement. */
void texture_pack_set_widescreen(int on);
/* 1 when the source last bound on `stage` is a [wide] stretch overlay. */
int texture_pack_wide_stretch(unsigned stage);
/* The source id texture_pack_bind last saw on a stage ("" when none), for diagnostics. */
const char *texture_pack_stage_id(unsigned stage);
/* Replacements resident now and the budget they share (cache_mb), in bytes; 0 without a pack. */
void texture_pack_stats(uint64_t *resident_bytes, uint64_t *budget_bytes);

#ifdef __cplusplus
}
#endif
#endif
