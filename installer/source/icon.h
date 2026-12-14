#pragma once
#include <stddef.h>
#include <stdint.h>
/* 256x256 JPEG for the home menu from icon0.png or icon0.dds (either may be NULL). Caller frees. */
uint8_t *px_icon_jpeg(const uint8_t *png, size_t png_size, const uint8_t *dds, size_t dds_size, size_t *out_size);
