// Stand-in for fldigi's nanoIO.h. Hardware CW/FSK keying through a nanoIO
// interface (serial) is left out of SimpleDigi; these are no-op hooks in
// compat/shim.cxx and use_nanoIO stays false.
#ifndef NANOIO_H
#define NANOIO_H
#include <string>
extern bool use_nanoIO;
extern void set_nanoCW();
extern void set_nanoWPM(int wpm);
extern void set_nano_dash2dot(float wt);
#endif
