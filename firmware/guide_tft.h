#ifndef GUIDE_TFT_H
#define GUIDE_TFT_H
#include <stdint.h>
void guide_tft_init(void);
void guide_tft_fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t color);
void guide_tft_pixels(unsigned x, unsigned y, unsigned w, unsigned h, const uint16_t *colors);
unsigned guide_tft_id(void);
uint32_t guide_tft_readback(void);
#endif
