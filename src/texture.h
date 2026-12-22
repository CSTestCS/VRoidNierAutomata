#pragma once
#include "common.h"
Image resizePow2(const Image& in, int maxSize);
// Mip-mapped DDS. dxgi: 71/72 = BC1, 77/78 = BC3.
Bytes encodeDds(Image img, int dxgi);
Image solid(int size, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
