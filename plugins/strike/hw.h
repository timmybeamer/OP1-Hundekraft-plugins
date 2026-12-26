/* a few places in the core, for Shift and for putting a knob back where it belongs */
#ifndef ST_SHIFT
#define ST_SHIFT (*(volatile uint8_t *)0x01DD7F78)
#define ST_PATCH_FX(pos, w) (((void (*)(void *, const int16_t *))0x019FF664)((void *)(((pos) ? 0x01DDD9A8 : 0x01DDD7E8) \
        + (*(volatile int *)((pos) ? 0xFF8016D8 : 0xFF8016D4) & 7) * 0x38), (w)))
#define ST_RANGE(i) ((const volatile int16_t *)(0x01DE5C50 + 5 * 0x30 + (i) * 6))
#endif
