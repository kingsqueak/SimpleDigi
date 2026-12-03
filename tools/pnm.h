// pnm.h -- reading a picture file to send (modem_decode tx -image).
#ifndef SIMPLEDIGI_PNM_H
#define SIMPLEDIGI_PNM_H
#include <vector>

// A binary PPM (P6) or PGM (P5), 255 levels, at most 4095 pixels a side, as
// RGB, 3 bytes a pixel. False: not such a file.
bool read_pnm(const char *path, std::vector<unsigned char> &rgb, int &w, int &h);

#endif
