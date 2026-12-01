// PoC: UI header, emptied.
#ifndef POC_confdialog_H
#define POC_confdialog_H
#include "fltk_stub.h"
#include "Viewer.h"   // the real confdialog.h includes it, which scamp.cxx relies on

// Settings-dialog widgets CW writes to directly (bandwidth and speed shown on
// the CW tab, keying calibration results). Invisible stand-ins: they keep the
// value written and nothing else (compat/shim.cxx).
struct PocValuator : PocWidget {
	double v = 0;
	double value() const { return v; }
	int value(double x) { v = x; return 1; }
};
struct PocOutput : PocWidget { void value(const char *) {} void value(double) {} };
typedef PocValuator Fl_Counter2;
typedef PocValuator Fl_Value_Slider2;
extern Fl_Counter2 *cntCWbandwidth, *cntcwsbandwidth, *cntCW_WPM, *cntr_nanoCW_WPM;
extern Fl_Value_Slider2 *sldrCWxmtWPM;
extern PocValuator *btn_cw_dtr_calibrate;
extern PocOutput *cwio_test_result, *out_CATkeying_compensation, *out_CATkeying_test_result;
extern Fl_Value_Slider2 *sldrHellBW;   // Hell: the receive filter bandwidth slider (compat/shim_c.cxx)
#endif
