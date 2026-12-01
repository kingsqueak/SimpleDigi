#ifndef POC_VIEWER_H
#define POC_VIEWER_H
#include "fltk_stub.h"
extern Fl_Double_Window *dlgViewer;
extern void viewaddchr(int ch, int freq, char c, int md);
extern void viewclearchannel(int ch);
#endif
