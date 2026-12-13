#ifndef APU_OUTPUT_H
#define APU_OUTPUT_H

/* Xbox speaker mixbins 0..5 in WAVEFORMATEXTENSIBLE channel order.
 * A 5.1 endpoint can call the last pair back or side speakers. */
#define APU_SURROUND_CHANNELS 6
#define APU_SURROUND_BACK_MASK 0x003fu
#define APU_SURROUND_SIDE_MASK 0x060fu

#endif
