// shim.cxx -- everything the unmodified PSK modem needs from the rest of
// fldigi, with no FLTK and no Qt.
//
// Three kinds of thing live here:
//   1. global state the modem reads (settings, status, current modem)
//   2. the spectrum service the modem borrows from the waterfall widget
//   3. the UI hooks, which here just collect text (in an engine: events)
#include <config.h>
#include <cstdarg>
#include <unistd.h>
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
#include "picture.h"
#include "confdialog.h"
#include "winkeyer.h"
#include "nanoIO.h"
#include "KYkeying.h"
#include "ICOMkeying.h"
#include "YAESUkeying.h"
#include "ptt.h"
#include <chrono>
#include "notify.h"
#include "sigid.h"
#include "data_io.h"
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
// REQ_FLUSH (MFSK picture send) waits for queued UI calls. Everything runs on
// the "UI thread" here and nothing is queued, so there is nothing to wait for.
// cbq[] holds no queues: this must not touch the object.
void qrunner::flush() {}
std::string PicsDir;   // where fldigi saves received pictures; unused headless
std::string AvatarDir;   // THOR: folder of avatar pictures (thor::m_thor_send_avatar)
// mode_info[] is built from the mode registry: modems/base/registry.cxx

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
	size_t Write(double *b, size_t n)
	{
		// An engine takes the audio itself, with its own limits: nothing piles up here.
		if (simpledigi::hook_sink && simpledigi::hook_sink->tx_audio(b, n)) return n;
		if (poc::tx_audio.size() + n > poc::max_tx_samples)
			poc::limit_hit("transmitted audio", "-maxtx");   // a modem that never stops transmitting
		poc::tx_audio.insert(poc::tx_audio.end(), b, b + n);
		return n;
	}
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
	"Cserial::SetDTR", "Cserial::SetRTS", "MilliSleep", "set_zdata",
	"put_image_start", "put_image_row", "put_image_end", "activate_mfsk_image_item",
	"set_olivia_tab_widgets", "set_contestia_tab_widgets", "activate_thor_image_item",
	"WK_send_char", "nano/KY/ICOM/FT keyer", "set_CWwpm", "put_cwRcvWPM", "flrig_cwio_send_text",
	"set_scope_xaxis_1", "zmsec",
	"notify_rsid", "init_modem", "toggleRSID", "note_qrg", "set_rtty/dominoex_tab_widgets", "rsid misc", "note_sigid" };
	std::vector<sigid_mark> sigid_marks;
	std::vector<rsid_event> rsid_heard;
	image_rx image;
	size_t max_tx_samples = 300 * 48000;   // set from the modem's rate and -maxtx by modem_decode
	size_t max_text = 4 << 20;             // 4 MB of received text
	void limit_hit(const char *what, const char *option)
	{
		fprintf(stderr, "modem_decode: stopped: %s over the limit%s%s%s\n", what,
			option ? " (raise it with " : "", option ? option : "", option ? ")" : "");
		fflush(stderr);
		if (simpledigi::hook_sink) simpledigi::hook_sink->fatal(what);   // an engine unkeys the radio first
		_exit(3);
	}
}
using namespace poc;
#define HOOK(n) calls[n]++

void put_rx_char(unsigned int c, int style)
{
	HOOK(0);
	// An engine keeps its own, bounded, copy of the text: nothing piles up here.
	if (simpledigi::hook_sink) { simpledigi::hook_sink->text(0, c, style); return; }
	if (!c) return;   // Throb prints NUL for idle symbols; a text widget shows nothing
	if (rx_text.size() >= max_text) limit_hit("received text", "-maxtext");
	rx_text += (char)c;
}
void put_echo_char(unsigned int c, int style) { HOOK(1); SINK->text(1, c, style); }
// The text, then ETX once (end of transmission), then NODATA: fldigi's
// transmit queue says "nothing waiting" after the end. NAVTEX reads until
// NODATA; returning ETX for ever made it build an endless string (2026-12-01:
// tens of GB, the kernel killed modem_decode). The call count is capped too.
// An engine's sink must follow the same rule (compat/hooksink.h, tx_char).
int  get_tx_char()
{
	HOOK(2);
	if (simpledigi::hook_sink) return simpledigi::hook_sink->tx_char();
	static size_t after_end = 0;
	if (tx_pos < tx_text.size()) return (unsigned char)tx_text[tx_pos++];
	if (after_end++ == 0) return GET_TX_CHAR_ETX;
	if (after_end > 10000000) limit_hit("calls for transmit text after its end", 0);
	return GET_TX_CHAR_NODATA;
}
void put_status(const char *m, double t, status_timeout a) { HOOK(3); if (verbose) fprintf(stderr, "status: %s\n", m); SINK->status(0, m, t, a == STATUS_DIM); }
void put_Status1(const char *m, double t, status_timeout a) { HOOK(4); if (verbose) fprintf(stderr, "status1: %s\n", m); SINK->status(1, m, t, a == STATUS_DIM); }
void put_Status2(const char *m, double t, status_timeout a) { HOOK(5); if (verbose) fprintf(stderr, "status2: %s\n", m); SINK->status(2, m, t, a == STATUS_DIM); }
void put_MODEstatus(trx_mode m) { HOOK(6); SINK->mode_status((int)m); }
void put_MODEstatus(const char *fmt, ...)   // mode label as text (Olivia, Contestia: "OLIVIA 8/500 ...")
{
	HOOK(6);
	if (simpledigi::hook_sink) {
		char msg[256];
		va_list sp; va_start(sp, fmt); vsnprintf(msg, sizeof msg, fmt, sp); va_end(sp);
		simpledigi::hook_sink->status(simpledigi::HookSink::STATUS_MODE, msg, 0, false);
	}
	if (!verbose) return;
	va_list ap; va_start(ap, fmt);
	fputs("mode: ", stderr); vfprintf(stderr, fmt, ap); fputc('\n', stderr);
	va_end(ap);
}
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
	if (view_text[ch].size() >= 65536) return;   // the scanner's per-channel text: bounded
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

// ---- image-row: received pictures (MFSK, THOR), row by row ---------------------
// Called by the headless picture buffer (compat/picture.cxx). In the engine
// these become the image-row event; here the last picture is kept for
// modem_decode -image.
void put_image_start(int width, int height)
{
	HOOK(38);
	if (simpledigi::hook_sink) { simpledigi::hook_sink->image_start(width, height); return; }
	image.width = width; image.height = height; image.rows = 0; image.ended = false;
	image.pictures++;
	image.rgb.assign((size_t)width * height * 3, 0);
	if (verbose) fprintf(stderr, "image: start %dx%d\n", width, height);
}
void put_image_row(int row, int width, const unsigned char *rgb)
{
	HOOK(39);
	if (simpledigi::hook_sink) { simpledigi::hook_sink->image_row(row, width, rgb); return; }
	if (row < 0 || row >= image.height || width != image.width) return;
	memcpy(&image.rgb[(size_t)row * width * 3], rgb, (size_t)width * 3);
	image.rows++;
}
void activate_mfsk_image_item(bool) { HOOK(41); }   // the "send picture" menu item
void activate_thor_image_item(bool) { HOOK(44); }

// Olivia and Contestia call these when a mode is chosen, to show its tones and
// bandwidth on the settings tab. fldigi's versions (fl_digi.cxx) also set the
// FEC integration depth the decoder uses, when "reset FEC" is on (default);
// that part is kept, same arithmetic. Not UI: a settings rule.
static int default_integ(int tones, int bw)
{
	if (tones < 1) tones = 1;
	int depth = (8 * (1 << bw)) / (1 << tones), lo = 4, hi = 4 * (1 << bw);
	return depth < lo ? lo : depth > hi ? hi : depth;
}
void set_olivia_default_integ()
{
	if (!progdefaults.olivia_reset_fec) return;
	progdefaults.oliviasinteg = default_integ(progdefaults.oliviatones, progdefaults.oliviabw);
}
void set_olivia_tab_widgets() { HOOK(42); set_olivia_default_integ(); }
void set_contestia_default_integ()
{
	if (!progdefaults.contestia_reset_fec) return;
	progdefaults.contestiasinteg = default_integ(progdefaults.contestiatones, progdefaults.contestiabw);
}
void set_contestia_tab_widgets() { HOOK(43); set_contestia_default_integ(); }
void put_image_end(int rows_received, int height)
{
	HOOK(40);
	if (simpledigi::hook_sink) { simpledigi::hook_sink->image_end(rows_received, height); return; }
	image.ended = true;
	if (verbose) fprintf(stderr, "image: end, %d of %d rows\n", rows_received, height);
}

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

// ---- CW -------------------------------------------------------------------------
// Hardware CW keying is left out: WinKeyer, nanoIO, Kenwood/Elecraft, Icom and
// Yaesu CAT keying, FLRIG, GPIO, and DTR/RTS on a serial port (the dummy
// Cserial above never opens). These hooks are no-ops; with the default
// settings CW keys only the audio tone (modem::ModulateXmtr).
bool use_nanoIO = false;
PTT *push2talk = 0;   // PTT device; CW keys DTR/RTS on its port only if CW_KEYLINE_on_ptt_port
void WK_reset_timing() { HOOK(45); }
void WK_set_comp() { HOOK(45); }
int  WK_send_char(int) { HOOK(45); return 0; }
void WK_set_wpm() { HOOK(45); }
void set_nanoCW() { HOOK(46); }
void set_nanoWPM(int) { HOOK(46); }
void set_nano_dash2dot(float) { HOOK(46); }
void set_KYkeyer() { HOOK(46); }
void KYkeyer_send_char(int) { HOOK(46); }
void set_ICOMkeyer() { HOOK(46); }
void ICOMkeyer_send_char(int) { HOOK(46); }
void set_FTkeyer() { HOOK(46); }
void FTkeyer_send_char(int) { HOOK(46); }
void flrig_cwio_send_text(std::string) { HOOK(49); }
// UI: the speed slider, the received speed, the scope's threshold line
void set_CWwpm() { HOOK(47); }
void put_cwRcvWPM(double wpm) { HOOK(48); SINK->cw_speed(wpm); if (verbose) fprintf(stderr, "cw: %.0f wpm\n", wpm); }
void set_scope_xaxis_1(double) { HOOK(50); }
const unsigned long zmsec(void)   // wall-clock milliseconds (keying calibration only)
{
	HOOK(51);
	return (unsigned long)std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::system_clock::now().time_since_epoch()).count();
}
// fldigi's serial-port baud rate table (configuration.cxx), for the CW key line
int configuration::BaudRate(size_t n)
{
	static const int rates[] = { 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800 };
	return n < sizeof rates / sizeof *rates ? rates[n] : 1200;
}
// Settings-dialog widgets CW writes to: invisible, keep the last value
static PocValuator w_cntCWbandwidth, w_cntcwsbandwidth, w_cntCW_WPM, w_cntr_nanoCW_WPM, w_sldrCWxmtWPM, w_btn_cw_dtr_calibrate;
static PocOutput w_out1, w_out2, w_out3;
Fl_Counter2 *cntCWbandwidth = &w_cntCWbandwidth, *cntcwsbandwidth = &w_cntcwsbandwidth,
	*cntCW_WPM = &w_cntCW_WPM, *cntr_nanoCW_WPM = &w_cntr_nanoCW_WPM;
Fl_Value_Slider2 *sldrCWxmtWPM = &w_sldrCWxmtWPM;
PocValuator *btn_cw_dtr_calibrate = &w_btn_cw_dtr_calibrate;
PocOutput *cwio_test_result = &w_out1, *out_CATkeying_compensation = &w_out2, *out_CATkeying_test_result = &w_out3;

// ---- RSID -------------------------------------------------------------------------
// cRsId::apply() reports an RSID through these. In the engine they become the
// rsid event; switching modem is the modem host's decision. Here they are
// recorded (modem_decode -rsid prints them) and nothing switches.
static void rsid_record(trx_mode mode, int freq, bool eot, bool sw)
{
	if (simpledigi::hook_sink) { simpledigi::hook_sink->rsid((int)mode, freq, eot, sw); return; }   // an engine keeps no list here
	if (!rsid_heard.empty()) {   // apply() reports one RSID through several of these
		rsid_event &l = rsid_heard.back();
		if (l.mode == mode && l.freq == freq && l.eot == eot) { l.switch_requested |= sw; return; }
	}
	rsid_heard.push_back({ (long)mode, freq, eot, sw });
}
void notify_rsid(trx_mode mode, int afreq) { HOOK(52); rsid_record(mode, afreq, false, false); }
void notify_rsid_eot(trx_mode mode, int afreq) { HOOK(52); rsid_record(mode, afreq, true, false); }
void init_modem(trx_mode mode, int freq) { HOOK(53); rsid_record(mode, freq, false, true); }
void init_modem_squelch(trx_mode mode, int freq) { HOOK(53); rsid_record(mode, freq, false, true); }
// rsid_auto_disable: RSID receive switches itself off after one RSID (a setting)
void toggleRSID() { HOOK(54); progdefaults.rsid = !progdefaults.rsid; }
void note_qrg(bool, const char *, const char *, trx_mode, unsigned long long, int) { HOOK(55); }   // log "before RSID" frequency
void set_rtty_tab_widgets() { HOOK(56); }        // RTTY/DominoEX settings tabs: display only
void set_dominoex_tab_widgets() { HOOK(56); }
void rsid_eot_squelch() { HOOK(57); }
void pskmail_notify_rsid(trx_mode) { HOOK(57); }
bool bcast_rsid_kiss_frame(int, int, int, int, int) { HOOK(57); return false; }
int data_io_enabled = DISABLED_IO;   // ARQ/KISS data interfaces (kiss_io.cxx): none here

// fldigi sets these when it starts (configuration::readDefaultsXML), not in the
// settings defaults: which modes RSID listens for and sends, video ID, CW ID.
void fldigi_startup_defaults()
{
	progdefaults.rsid_rx_modes.set();
	progdefaults.rsid_tx_modes.set().reset(MODE_CW).reset(MODE_PSK31).reset(MODE_RTTY);
	progdefaults.videoid_modes = progdefaults.rsid_tx_modes;
	progdefaults.cwid_modes.set().reset(MODE_CW);
	progdefaults.visible_modes.set();
}

// ---- SigID ------------------------------------------------------------------------
// sigid_trx.cxx reports each newly identified signal here (fldigi: a clickable
// mark in the receive pane). In the engine: a sigid event.
void note_sigid(trx_mode mode, std::string label, double audio_freq, int confidence)
{
	HOOK(58);
	if (simpledigi::hook_sink) { simpledigi::hook_sink->sigid((int)mode, label.c_str(), audio_freq, confidence); return; }
	sigid_marks.push_back({ (long)mode, label, audio_freq, confidence });
}
