// PoC stand-in for the FLTK waterfall widget. The modems use the waterfall
// as a spectrum service (power per Hz), so that part is kept and the
// drawing is dropped.
#ifndef _WF_H
#define _WF_H
#include "fltk_stub.h"
#include "complex.h"
#define WF_FFTLEN     8192
#define WF_SAMPLERATE 8000
#define WF_BLOCKSIZE  512
#define IMAGE_WIDTH   4000
struct RGB { uchar R, G, B; };
struct RGBI { uchar R, G, B, I; };
class waterfall {
public:
	waterfall();
	~waterfall();
	void   sig_data(double *sig, int len);   // 8 kHz samples in
	double Pwr(int i) { return (i > 0 && i < IMAGE_WIDTH) ? pwr[i] : 0.0; }
	double powerDensity(double f0, double bw);
	double powerDensityMaximum(int bw_nb, const int (*bw)[2]) const;
	unsigned long long rfcarrier() { return rfc; }
	void   rfcarrier(unsigned long long f) { rfc = f; }
	void   redraw_marker() {}   // repaint the carrier marker: nothing to paint
	int    Carrier() { return carrier; }
	void   Carrier(int f) { carrier = f; }
	void   Bandwidth(int) {}   // the receive filter marker width (CW); nothing to draw
	bool   USB() { return usb; }
	void   USB(bool b) { usb = b; }
	enum { WF_NOP, WF_AFC_BW, WF_SIGNAL_SEARCH, WF_SQUELCH, WF_CARRIER, WF_MODEM, WF_SCROLL };
	bool   Reverse() { return reverse; }
	void   Reverse(bool b) { reverse = b; }
private:
	void   fft();
	double *circ, *win, *pwr;
	int    fill;
	int    carrier;
	unsigned long long rfc = 0;   // RF carrier in Hz, from the rig; 0 here
	bool   usb, reverse;
};
extern waterfall *wf;
#endif
