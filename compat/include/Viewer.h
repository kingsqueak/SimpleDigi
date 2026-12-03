#ifndef POC_VIEWER_H
#define POC_VIEWER_H
#include "fltk_stub.h"
#include "viewpsk.h"   // as the real Viewer.h does (brings NULLFREQ)
extern void viewaddchr(int ch, int freq, char c, int md);
extern void viewclearchannel(int ch);
#endif
