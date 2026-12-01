// Stand-in for fldigi's YAESUkeying.h. CW keying through Yaesu CAT commands is left
// out of SimpleDigi; these are no-op hooks in compat/shim.cxx.
#ifndef FTKEYING_H
#define FTKEYING_H
extern void set_FTkeyer();
extern void FTkeyer_send_char(int);
#endif
