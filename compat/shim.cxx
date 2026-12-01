// shim.cxx -- everything the unmodified PSK modem needs from the rest of
// fldigi, with no FLTK and no Qt.
//
// Three kinds of thing live here:
//   1. global state the modem reads (settings, status, current modem)
//   2. the spectrum service the modem borrows from the waterfall widget
//   3. the UI hooks, which here just collect text (in an engine: events)
#include <config.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "configuration.h"
#include "status.h"
#include "modem.h"
#include "trx.h"
#include "main.h"
#include "fl_digi.h"
#include "Viewer.h"
#include "testsigs.h"
#include "test_signal.h"
#include "psk_browser.h"
#include "rxmon.h"
#include "macros.h"
#include "arq_io.h"
#include "debug.h"
#include "qrunner.h"
#include "gfft.h"
#include "rtty.h"
#include "soundconf.h"
#include "serial.h"
#include "field_def.h"
#include "poc.h"
#include "hooksink.h"

simpledigi::HookSink *simpledigi::hook_sink = 0;
#define SINK if (simpledigi::hook_sink) simpledigi::hook_sink

// ---- 1. global state ------------------------------------------------------
// The settings struct and its defaults come from the same macro list fldigi
// uses, so every default is the real one.
#undef ELEM_
#define ELEM_(type_, var_, tag_, doc_, ...) __VA_ARGS__,
configuration progdefaults = { CONFIG_LIST };
#undef ELEM_

status progStatus = {};

modem *active_modem = 0;
state_t trx_state = STATE_RX;
bool bHistory = false;
bool mailclient = false, mailserver = false;
bool PERFORM_CPS_TEST = false;
qrunner *cbq[NUM_QRUNNER_THREADS];
const struct mode_info_t mode_info[NUM_MODES] = {};

static PocWidget hidden;
Fl_Double_Window *dlgViewer = &hidden;
Fl_Double_Window *test_signal_window = 0;
PocWidget *btn_imd_on = &hidden, *xmtimd = &hidden, *btnNoiseOn = &hidden, *noiseDB = &hidden;

// ---- transmit audio sink --------------------------------------------------
SoundBase::SoundBase() : sample_frequency(8000) {}
SoundBase::~SoundBase() {}
class SoundCapture : public SoundBase {
public:
	int    Open(int, int) { return 0; }
	void   Close(unsigned) {}
	void   Abort(unsigned) {}
	size_t Write(double *b, size_t n) { poc::tx_audio.insert(poc::tx_audio.end(), b, b + n); return n; }
	size_t Write_stereo(double *l, double *, size_t n) { return Write(l, n); }
	size_t Read(float *, size_t) { return 0; }
	void   flush(unsigned) {}
	bool   must_close(int) { return false; }
};
static SoundCapture capture;
SoundBase *TXscard = &capture;
SoundBase *RXscard = 0;

// ---- 2. spectrum service --------------------------------------------------
waterfall *wf = 0;
static g_fft<double> *wfft = 0;
static std::complex<double> *wfbuf = 0;

waterfall::waterfall() : fill(0), carrier(1000), usb(true), reverse(false)
{
	circ = new double[WF_FFTLEN]();
	win  = new double[WF_FFTLEN];
	pwr  = new double[IMAGE_WIDTH + 1]();
	for (int i = 0; i < WF_FFTLEN; i++) {   // Blackman
		double x = 2.0 * M_PI * i / (WF_FFTLEN - 1);
		win[i] = 0.42 - 0.5 * cos(x) + 0.08 * cos(2 * x);
	}
	wfft = new g_fft<double>(WF_FFTLEN);
	wfbuf = new std::complex<double>[WF_FFTLEN];
}
waterfall::~waterfall() { delete [] circ; delete [] win; delete [] pwr; }

void waterfall::sig_data(double *sig, int len)
{
	for (int n = 0; n < len; n++) {
		circ[WF_FFTLEN - WF_BLOCKSIZE + fill] = sig[n];
		if (++fill < WF_BLOCKSIZE) continue;
		fft();
		memmove(circ, circ + WF_BLOCKSIZE, (WF_FFTLEN - WF_BLOCKSIZE) * sizeof(double));
		fill = 0;
	}
}

void waterfall::fft()
{
	const double vscale = 2.0 / WF_FFTLEN, scale = WF_FFTLEN / 8000.0;
	memset((void *)wfbuf, 0, WF_FFTLEN * sizeof(*wfbuf));
	double *p = reinterpret_cast<double *>(wfbuf);
	for (int i = 0; i < WF_FFTLEN; i++) p[i] = win[i] * circ[i] * vscale;
	wfft->RealFFT(wfbuf);
	for (int i = 1; i < IMAGE_WIDTH; i++)
		pwr[i] = norm(wfbuf[(int)round(scale * i)]);
}

double waterfall::powerDensity(double f0, double bw)
{
	int lo = (int)(f0 - bw / 2), hi = (int)(f0 + bw / 2);
	if (lo < 0 || hi > IMAGE_WIDTH) return 0.0;
	double s = 0;
	for (int i = lo; i <= hi; i++) s += pwr[i];
	return s / (bw + 1);
}

// Frequency of the maximum power in each band, weighted by power. Used for
// AFC. Same arithmetic as WFdisp::powerDensityMaximum (waterfall.cxx).
double waterfall::powerDensityMaximum(int bw_nb, const int (*bw)[2]) const
{
	if (bw_nb < 1) return carrier;
	std::vector<int> fmax(bw_nb, carrier);
	std::vector<double> pnbw(bw_nb, 0.0);
	for (int i = 0; i < bw_nb; i++) {
		int lo = carrier + bw[i][0]; if (lo <= 0) lo = 0;
		int hi = carrier + bw[i][1]; if (hi > IMAGE_WIDTH) hi = IMAGE_WIDTH;
		double mx = 0;
		for (int n = lo; n < hi; n++) {
			if (pwr[n] > mx) { mx = pwr[n]; fmax[i] = n; }
			pnbw[i] += pwr[n];
		}
		if (pnbw[i] == 0) return carrier;
	}
	int fmid = 0;
	double total = 0;
	for (int i = 0; i < bw_nb; i++) total += pnbw[i];
	for (int i = 0; i < bw_nb; i++) fmid += fmax[i] * pnbw[i] / total;
	return fmid;
}

// ---- 3. UI hooks ----------------------------------------------------------
namespace poc {
	std::string rx_text, tx_text;
	size_t tx_pos = 0;
	std::vector<double> tx_audio;
	bool verbose = false;
	double last_metric = 0, last_freq = 0;
	int calls[N_HOOKS];
	int view_freq[MAX_VIEW];
	std::string view_text[MAX_VIEW];
	const char *hook_names[N_HOOKS] = { "put_rx_char", "put_echo_char", "get_tx_char",
		"put_status", "put_Status1", "put_Status2", "put_MODEstatus", "put_freq",
		"put_Bandwidth", "set_scope_mode", "set_phase", "callback_set_metric",
		"viewaddchr", "viewclearchannel", "center_rxfilt_at_track",
		"trx_xmit_wfall_queue", "pskmail_notify_s2n", "debug::log", "put_sec_char", "set_scope", "set_video", "start_tx",
	"flrig_fskio_send_text", "flrig_get_idles", "flrig_get_stopbits", "flrig_get_baud",
	"start_deadman", "stop_deadman", "nano_send_char", "Nav_send_char", "WKFSK_send_char", "QsoHelper", "Cserial::OpenPort", "Cserial::ClosePort",
	"Cserial::SetDTR", "Cserial::SetRTS", "MilliSleep", "set_zdata" };
}
using namespace poc;
#define HOOK(n) calls[n]++

void put_rx_char(unsigned int c, int style) { HOOK(0); if (simpledigi::hook_sink) { simpledigi::hook_sink->text(0, c, style); return; } if (c) rx_text += (char)c; }   // Throb prints NUL for idle symbols; a text widget shows nothing
void put_echo_char(unsigned int c, int style) { HOOK(1); SINK->text(1, c, style); }
int  get_tx_char() { HOOK(2); if (simpledigi::hook_sink) return simpledigi::hook_sink->tx_char(); return tx_pos < tx_text.size() ? (unsigned char)tx_text[tx_pos++] : GET_TX_CHAR_ETX; }
void put_status(const char *m, double t, status_timeout a) { HOOK(3); if (verbose) fprintf(stderr, "status: %s\n", m); SINK->status(0, m, t, a == STATUS_DIM); }
void put_Status1(const char *m, double t, status_timeout a) { HOOK(4); if (verbose) fprintf(stderr, "status1: %s\n", m); SINK->status(1, m, t, a == STATUS_DIM); }
void put_Status2(const char *m, double t, status_timeout a) { HOOK(5); if (verbose) fprintf(stderr, "status2: %s\n", m); SINK->status(2, m, t, a == STATUS_DIM); }
void put_MODEstatus(trx_mode m) { HOOK(6); SINK->mode_status((int)m); }
void put_freq(double f) { HOOK(7); last_freq = f; SINK->frequency(f); }
void put_Bandwidth(int bw) { HOOK(8); SINK->bandwidth(bw); }
void set_scope_mode(Digiscope::scope_mode) { HOOK(9); }
void set_phase(double p, double q, bool h) { HOOK(10); SINK->phase(p, q, h); }
void callback_set_metric(double m) { HOOK(11); last_metric = m; SINK->metric(m); }
void viewaddchr(int ch, int freq, char c, int)
{
	HOOK(12);
	if (simpledigi::hook_sink) { simpledigi::hook_sink->channel_char(ch, freq, c); return; }   // an engine keeps its own text; do not pile it up here
	if (ch < 0 || ch >= MAX_VIEW) return;
	if (freq > 0 && freq < 4000) view_freq[ch] = freq;
	if (c >= 32 || c == '\n') view_text[ch] += (c == '\n' ? ' ' : c);
}
void viewclearchannel(int ch) { HOOK(13); SINK->channel_clear(ch); }
void center_rxfilt_at_track() { HOOK(14); }
void trx_xmit_wfall_queue(int, const double *, size_t) { HOOK(15); }
void pskmail_notify_s2n(double, double, double) { HOOK(16); }
void put_sec_char(char c) { HOOK(18); SINK->text(2, (unsigned char)c, 0); }   // DominoEX secondary channel text
void start_tx() { HOOK(21); }   // NAVTEX: its transmit queue asks the UI to switch to transmit
// logbook records (NAVTEX bulletins, SYNOP weather reports): dropped
QsoHelper::QsoHelper(int) : qso_rec(0) { HOOK(31); }
QsoHelper::~QsoHelper() {}
void QsoHelper::Push(ADIF_FIELD_POS, const std::string &) {}
// RTTY transmit keying outputs (rig FSK through FLRIG, nanoIO, Navigator, WinKeyer, serial port)
// Serial port keying (DTR/RTS) of a rig's FSK input: left out. fldigi's
// serial.cxx opens real devices; the engine has no hardware outputs yet.
#ifndef __MINGW32__   // the Windows class (serial.h) has an inline constructor and a BOOL OpenPort
Cserial::Cserial() : fd(-1) {}
Cserial::~Cserial() {}
bool Cserial::OpenPort() { HOOK(32); return false; }
#else
BOOL Cserial::OpenPort() { HOOK(32); return FALSE; }
#endif
void Cserial::ClosePort() { HOOK(33); }
void Cserial::SetDTR(bool) { HOOK(34); }
void Cserial::SetRTS(bool) { HOOK(35); }
Cserial rigio;
bool bHighSpeed = false;   // set by the history/high-speed receive loop, which is not here
void MilliSleep(long) { HOOK(36); }   // modems pace themselves with this; audio time is not wall time here
void set_zdata(cmplx *d, int n) { HOOK(37); SINK->scope_xy(d, n); }
bool use_Nav = false;
void flrig_fskio_send_text(std::string) { HOOK(22); }
void flrig_get_idles() { HOOK(23); }
void flrig_get_stopbits() { HOOK(24); }
void flrig_get_baud() { HOOK(25); }
void start_deadman() { HOOK(26); }
void stop_deadman() { HOOK(27); }
void nano_send_char(int) { HOOK(28); }
void Nav_send_char(int) { HOOK(29); }
void WKFSK_send_char(int) { HOOK(30); }
void set_scope(double *d, int n, bool a) { HOOK(19); SINK->scope(2, d, n, a); }   // oscilloscope trace
void set_video(double *d, int n, bool a) { HOOK(20); SINK->scope(3, d, n, a); }   // video (signal picture) trace
bool psk_browser_keeps_text() { return false; }

debug::level_e debug::level = debug::INFO_LEVEL;
unsigned int debug::mask = ~0u;
void debug::log(level_e lvl, const char *func, const char *, int, const char *fmt, ...)
{
	HOOK(17);
	if (simpledigi::hook_sink) {
		char msg[512];
		va_list sp; va_start(sp, fmt); vsnprintf(msg, sizeof msg, fmt, sp); va_end(sp);
		simpledigi::hook_sink->log((int)lvl, func, msg);
	}
	if (!verbose) return;
	va_list ap; va_start(ap, fmt);
	fprintf(stderr, "log %s: ", func); vfprintf(stderr, fmt, ap); fputc('\n', stderr);
	va_end(ap);
}
