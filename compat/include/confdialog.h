// PoC: UI header, emptied.
#ifndef POC_confdialog_H
#define POC_confdialog_H
#include "fltk_stub.h"
#include "Viewer.h"   // the real confdialog.h includes it, which scamp.cxx relies on

// Settings-dialog widgets a modem writes to directly (Hell's bandwidth
// slider). Invisible stand-ins: they keep the value written and nothing else.
struct PocValuator : PocWidget {
	double v = 0;
	double value() const { return v; }
	int value(double x) { v = x; return 1; }
};
typedef PocValuator Fl_Counter2;
typedef PocValuator Fl_Value_Slider2;
extern Fl_Value_Slider2 *sldrHellBW;   // Hell: the receive filter bandwidth slider (compat/shim_c.cxx)
#endif
