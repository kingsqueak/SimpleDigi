// Stand-in for fldigi's KYkeying.h. CW keying through Kenwood and Elecraft CAT commands is left
// out of SimpleDigi; these are no-op hooks in compat/shim.cxx.
#ifndef KYKEYING_H
#define KYKEYING_H
extern void set_KYkeyer();
extern void KYkeyer_send_char(int);
#endif
