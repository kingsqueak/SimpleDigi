// modem_base.h -- the base class of a modernised modem.
//
// What fldigi's modem class (modem.h) gave a modem and DSP code needs, with
// every global taken out: the carrier and its limits, the transmit
// frequency, the metric and signal quality, reverse. Everything else comes
// from the ModemContext (context.h) the modem was made with.
//
// What is NOT here, because it is the host's now (host/txout.h): the
// transmit level and limiter, the soft start, CW ID, video ID, the pretone,
// the PTT tone. A modem writes plain samples to its transmit audio sink.
//
// The helpers named after fldigi's UI hooks (put_rx_char, put_status,
// set_phase, get_tx_char, ModulateXmtr, ...) are members here and go to the
// context. A modem's source can keep calling them by those names; it must
// not include the fldigi headers that declare the global ones (fl_digi.h,
// waterfall.h, trx.h, main.h, modem.h), so that
// a call the base class does not have fails to compile instead of quietly
// reaching a global. docs/MODERNISING.md has the steps.
#ifndef SIMPLEDIGI_MODEM_BASE_H
#define SIMPLEDIGI_MODEM_BASE_H
#include <cmath>
#include <memory>
#include "modem_api.h"
#include "context.h"

#ifndef TWOPI
#define TWOPI (2.0 * M_PI)
#endif

namespace simpledigi {

// The settings every modernised modem uses, by fldigi's names (they are the
// keys of the settings file).
struct BaseSettings {
	int    LowFreqCutoff = 0;       // the carrier is kept inside these, less half the bandwidth
	int    HighFreqCutoff = 3000;
	int    TxOffset = 0;            // transmit this many hertz below the receive carrier
	double StatusTimeout = 15.0;    // how long an S/N or IMD status line stays
	bool   StatusDim = true;        // ... and whether it is then dimmed (true) or cleared
	bool   SquelchSignal = true;    // the squelch also wants signal_heard() (a modem that asks)
};

// fldigi's modem.h has macros of these three names. A file that still
// includes both headers (a host that runs both kinds of modem) gets the
// enumerators here and keeps the macros, which have the same values.
#pragma push_macro("OUTBUFSIZE")
#pragma push_macro("SIGSEARCH")
#pragma push_macro("QUALITYDEPTH")
#undef OUTBUFSIZE
#undef SIGSEARCH
#undef QUALITYDEPTH

class ModemBase : public Modem {
public:
	enum { OUTBUFSIZE = 65536, SIGSEARCH = 5, QUALITYDEPTH = 5 };

	ModemBase(trx_mode mode, const ModemContext &context);

	// ---- simpledigi::Modem ----------------------------------------------
	void init() override;
	void shutdown() override {}
	void rx_flush() override {}
	void settings_changed() override;
	int  tx_process() override { return 0; }
	void set_stopflag(bool b) override { stopflag = b; }
	void set_freq(double hz) override;
	int  get_freq() const override { return (int)(frequency + 0.5); }
	double get_txfreq_woffset() const override { return tx_frequency - base.TxOffset; }
	void set_reverse(bool on) override;
	bool get_reverse() const override { return reverse; }
	void searchDown() override {}
	void searchUp() override {}
	void snap_to_signal() override { set_sigsearch(SIGSEARCH); }
	trx_mode get_mode() const override { return mode; }
	int  get_samplerate() const override { return samplerate; }
	double get_bandwidth() const override { return bandwidth; }
	unsigned get_cap() const override { return cap; }

	bool get_stopflag() const { return stopflag; }
	double get_txfreq() const { return (cap & CAP_TX) ? tx_frequency : 0; }
	void set_freqlock(bool on);
	bool freqlocked() const { return freqlock; }
	void set_sigsearch(int n) { sigsearch = n; }
	double get_metric() const { return metric; }

protected:
	// The modem's own settings: the table that declares them and the struct
	// they are read into. A modem with settings overrides this and calls
	// settings_changed() first thing in its constructor (the base class's
	// constructor cannot: the modem's struct does not exist yet).
	virtual void own_settings(const SettingDecl *&decls, int &n, void *&obj) { decls = 0; n = 0; obj = 0; }
public:
	// Every setting this modem uses (the base class's and its own), with the
	// value each has now: for a host that lists or checks them.
	struct SettingRef { const SettingDecl *decl; const void *value; };
	int settings_table(SettingRef *out, int max);
protected:

	// ---- the context, by the names fldigi's modems use -------------------
	ModemContext ctx;
	BaseSettings base;
	static const RxControls default_rx;
	const RxControls &rx() const { return ctx.rx ? *ctx.rx : default_rx; }

	void put_rx_char(unsigned int c, int style = EventSink::STYLE_RECV) { if (ctx.events) ctx.events->text(EventSink::TEXT_RX, c, style); }
	void put_echo_char(unsigned int c, int style = EventSink::STYLE_XMIT) { if (ctx.events) ctx.events->text(EventSink::TEXT_ECHO, c, style); }
	void put_sec_char(char c) { if (ctx.events) ctx.events->text(EventSink::TEXT_SECONDARY, (unsigned char)c, EventSink::STYLE_RECV); }
	// A status line. With timed, it stays for the StatusTimeout setting and
	// is then dimmed or cleared as StatusDim says (fldigi: the S/N and IMD fields).
	void put_status(const char *msg, bool timed = false) { status(EventSink::STATUS_MAIN, msg, timed); }
	void put_Status1(const char *msg, bool timed = false) { status(EventSink::STATUS_1, msg, timed); }
	void put_Status2(const char *msg, bool timed = false) { status(EventSink::STATUS_2, msg, timed); }
	void put_MODEstatus(const char *msg) { if (ctx.events) ctx.events->status(EventSink::STATUS_MODE, msg, 0, false); }
	void set_phase(double phase, double quality, bool highlight) { if (ctx.events) ctx.events->phase(phase, quality, highlight); }
	void set_scope(double *data, int len, bool autoscale = true) { if (ctx.events) ctx.events->scope(EventSink::SCOPE_TRACE, data, len, autoscale); }
	void set_video(double *data, int len, bool autoscale = true) { if (ctx.events) ctx.events->scope(EventSink::SCOPE_VIDEO, data, len, autoscale); }
	void set_zdata(std::complex<double> *data, int len) { if (ctx.events) ctx.events->scope_xy(data, len); }
	void log(int level, const char *func, const char *msg) { if (ctx.events) ctx.events->log(level, func, msg); }

	// Transmit text: a character, TxText::NODATA or TxText::ETX.
	int  get_tx_char() { return ctx.tx_text ? ctx.tx_text->next() : (tx_text_ended ? (int)TxText::NODATA : (tx_text_ended = true, (int)TxText::ETX)); }
	// Transmit audio, as the modem made it (fldigi: ModulateXmtr).
	void ModulateXmtr(const double *buffer, int len) { if (ctx.tx_audio) ctx.tx_audio->write(buffer, len); }
	// The next samples begin (end) the transmission (fldigi: sig_start, sig_stop).
	void tx_soft_start() { if (ctx.tx_audio) ctx.tx_audio->soft_start(symlen); }
	void tx_soft_stop() { if (ctx.tx_audio) ctx.tx_audio->soft_stop(symlen); }
	// ... and take that back (fldigi: sig_start = false, sig_stop = false).
	void tx_soft_start_cancel() { if (ctx.tx_audio) ctx.tx_audio->soft_start_cancel(); }
	void tx_soft_stop_cancel() { if (ctx.tx_audio) ctx.tx_audio->soft_stop_cancel(); }

	// ---- what fldigi's base class did for DSP code -----------------------
	void set_bandwidth(double bw);
	void set_samplerate(int rate) { samplerate = rate; }
	void set_metric(double m) { metric = m; }
	void display_metric(double m);                 // sets it and reports it
	int  update_quality(int value, int mode = 0);  // a 0-100 quality value, averaged over the last calls
	int  get_quality(int mode = 0) const;
	virtual void s2nreport() {}                    // PSKmail's S/N report: there is no PSKmail here

	// ---- the squelch's second test (code review 2026-12-07, IQ#5) --------
	// Does the host's measurement of the noise (Spectrum::band_snr) show a
	// signal in this modem's band? fldigi's squelches go by each modem's own
	// metric, which noise alone often lifts past the squelch level (8PSK,
	// THOR, PSK-R: tests/sweep/awgn.md). A modem that asks this as well
	// prints nothing where there is only noise. The band is the modem's
	// (heard_centre(), heard_width()); the time starts at HEARD_BW_S / width
	// seconds (at least HEARD_MIN_S) and doubles up to HEARD_MAX_S, and a
	// signal heard over any of these times is heard: a strong one at once,
	// a weak one in a slow mode once enough of it has come (an energy test
	// needs about 8 s to hear DominoEX 4 at the S/N where it copies half its
	// text). Once heard, a signal counts as heard for heard_hold_s more.
	// True when the SquelchSignal setting is off and when the host does not
	// measure the noise; false while it has not yet (the first 64 ms).
	bool signal_heard();
	virtual double heard_centre() const { return frequency; }
	virtual double heard_width() const { return bandwidth; }
	static constexpr double HEARD_Z = 4.0;         // a signal: S/N this many sigma above none
	static constexpr double HEARD_BW_S = 400.0;
	static constexpr double HEARD_MIN_S = 0.25, HEARD_MAX_S = 8.0;
	double heard_hold_s = 0.5;
	// False: signal_heard() is always true. For a mode that copies text at a
	// lower S/N in its band than an energy test can hear (about -7 dB):
	// there the test would cost it decibels.
	bool heard_used = true;

	trx_mode mode;
	bool   stopflag = false;
	int    fragmentsize = 0;
	int    samplerate = 8000;
	bool   reverse = false;
	int    sigsearch = 0;
	int    symlen = 1;                // one symbol in samples, for the soft start
	double bandwidth = 0;
	double metric = 0;
	double frequency = 1000;          // the receive carrier, audio Hz: each modem has its own
	double tx_frequency = 1000;
	bool   freqlock = false;          // the transmit frequency stays when the receive carrier moves
	unsigned cap = CAP_RX | CAP_TX;
	// The transmit buffer, 512 KB: on the heap, so that a modem is small
	// enough to be a local variable (tests make dozens in one function).
	std::unique_ptr<double[]> outbuf_store{new double[OUTBUFSIZE]()};
	double *const outbuf = outbuf_store.get();

	// extended s/n reporting (PSKmail)
	double s2n_ncount = 0, s2n_sum = 0, s2n_sum2 = 0, s2n_metric = 0;
	bool   s2n_valid = false;

public:
	// multi-carrier counters (PSK): what a transmission was made of
	int numcarriers = 1;
	int symbols = 0;
	int acc_symbols = 0, char_symbols = 0, xmt_symbols = 0, ovhd_symbols = 0;
	int acc_samples = 0, char_samples = 0, xmt_samples = 0, ovhd_samples = 0;

private:
	void status(int slot, const char *msg, bool timed);
	int  quality[QUALITYDEPTH];
	int  quality_index = 0;
	bool tx_text_ended = false;
	long heard_seen = -1, heard_until = -1;
	bool heard_now = true;
};

#pragma pop_macro("QUALITYDEPTH")
#pragma pop_macro("SIGSEARCH")
#pragma pop_macro("OUTBUFSIZE")

} // namespace simpledigi
#endif
