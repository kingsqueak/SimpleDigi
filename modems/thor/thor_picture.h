// thor_picture.h -- headless picture send for THOR (SimpleDigi; see thor-pic.cxx).
// Received pictures and avatars leave through the image-row hooks (compat/include/picture.h).
#ifndef THOR_PICTURE_H
#define THOR_PICTURE_H

#include "picture.h"

// Send a picture while a THOR modem is active: w x h pixels, RGB, 3 bytes a
// pixel. Only THOR's sizes are sent: 59x74, 120x150, 240x300, 160x120,
// 320x240, 640x480. False for any other size or when THOR is not active.
bool thor_send_picture(const unsigned char *rgb, int w, int h, bool grey);
// The 59 x 74 avatar that thor::m_thor_send_avatar would load from a file.
void thor_stage_avatar(const unsigned char *rgb);

#endif
