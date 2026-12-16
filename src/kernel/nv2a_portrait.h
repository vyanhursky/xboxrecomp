#ifndef NV2A_PORTRAIT_H
#define NV2A_PORTRAIT_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { NV2A_PORTRAIT_SCALE = 3 };
/* Arm a square 32/128 capture at the raw NV2A color offset. The title waits
 * for its GPU fence before taking edge*edge*scale*scale*4 bytes of linear BGRA.
 * A null output discards the capture. */
void nv2a_portrait_begin(uint32_t color_offset, uint32_t edge);
int nv2a_portrait_take(uint32_t edge, uint8_t *bgra);

#ifdef __cplusplus
}
#endif
#endif
