// Stand-in for fldigi's ICOMkeying.h. CW keying through Icom CAT commands is left
// out of SimpleDigi; these are no-op hooks in compat/shim.cxx.
#ifndef ICOMKEYING_H
#define ICOMKEYING_H
extern void set_ICOMkeyer();
extern void ICOMkeyer_send_char(int);
#endif
