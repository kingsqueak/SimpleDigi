#ifndef POC_TESTSIGS_H
#define POC_TESTSIGS_H
#include "fltk_stub.h"
extern PocWidget *btn_imd_on, *xmtimd, *btnNoiseOn;
extern PocWidget *noiseDB;
// IFKP: the test-signal window's frequency offset (never on here; compat/shim_c.cxx)
struct PocValuator;
extern PocWidget *btnOffsetOn;
struct PocOffset : PocWidget { double value() const { return 0; } };
extern PocOffset *ctrl_freq_offset;
#endif
