// What is left of the stand-in for fldigi's picture widget (picture.h /
// picture.cxx, an FLTK widget that drew received and transmitted pictures):
// the image-row hooks, through which the bridge hands a modernised modem's
// pictures to modem_decode or an engine (compat/shim.cxx), and the reader of
// the picture files modem_decode sends. The widget stand-in itself and the
// file-based sending (picture_sender) went with the last modem that used
// them, WEFAX (S4b): a modem takes a picture in memory (send_picture()).
#ifndef picture_H
#define picture_H

#include <vector>

// image-row hooks (defined in compat/shim.cxx)
void put_image_start(int width, int height);
void put_image_row(int row, int width, const unsigned char *rgb);
void put_image_end(int rows_received, int height);

// Reads a binary PPM (P6) or PGM (P5) file with maxval 255 into RGB, 3 bytes
// a pixel. Headless stand-in for loading a picture file to send (fldigi
// loads PNG, JPEG, ... through FLTK). False if the file is not one of those.
bool read_pnm(const char *path, std::vector<unsigned char> &rgb, int &w, int &h);

#endif
