// mfsk_picture.h -- headless picture send for MFSK (SimpleDigi; see mfsk-pic.cxx).
// Received pictures leave through the image-row hooks (compat/include/picture.h).
#ifndef MFSK_PICTURE_H
#define MFSK_PICTURE_H

// Stage a picture to send: w x h pixels, RGB, 3 bytes a pixel, rows top to
// bottom. Then, while an MFSK modem is the active modem and transmitting,
// pic_TxSendColor() or pic_TxSendGrey() (mfsk.h) sends it.
bool mfsk_stage_picture(const unsigned char *rgb, int w, int h);
// Picture speed: 8 samples a pixel (normal), 4 (X2) or 2 (X4).
void mfsk_set_tx_speed(int samples_per_pixel);
// Stage a binary PPM or PGM file instead; returns 1 when it loaded.
int load_image(const char *path);
void pic_TxSendColor();
void pic_TxSendGrey();

#endif
