/* PS4NX: QR Code for a short text (byte mode, level M, versions 1-6: up to 106 bytes). */
#ifndef QR_ENCODE_H
#define QR_ENCODE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Writes size*size modules (1 = dark), row by row, into `modules` (capacity at least 41*41) and the side length into
 * size_out. 0 when the text is too long. */
int qr_encode(const char *text, uint8_t *modules, int capacity, int *size_out);

#ifdef __cplusplus
}
#endif
#endif
