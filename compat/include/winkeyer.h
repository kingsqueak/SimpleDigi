// Stand-in for fldigi's winkeyer.h. Hardware CW keying through a K1EL WinKeyer
// (serial) is left out of SimpleDigi; these are no-op hooks in compat/shim.cxx.
#ifndef WINKEYER_H
#define WINKEYER_H
extern void WK_reset_timing();
extern void WK_set_comp();
extern int  WK_send_char(int c);
extern void WK_set_wpm();
#endif
